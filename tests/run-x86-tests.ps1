[CmdletBinding()]
param(
    [switch]$KeepArtifacts,
    [switch]$Coverage
)

$ErrorActionPreference = 'Stop'

# Inherit the no-error-dialog mode in native child processes, so a crash
# reports an exit code instead of leaving a Windows error window open.
Add-Type -TypeDefinition 'using System.Runtime.InteropServices; public static class KmyTestErrorMode { [DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint mode); }'

$repoRoot = Split-Path -Parent $PSScriptRoot
$buildRoot = Join-Path $repoRoot 'build\x86-tests'
$buildDir = Join-Path $buildRoot ([Guid]::NewGuid().ToString())
$compiler = Join-Path $buildDir 'kmyc-x86-tests.exe'
$runtimeSource = Join-Path $repoRoot 'Runtime C Functions\runtime.c'
$runtimeObject = Join-Path $repoRoot 'Runtime C Functions\runtime.o'

New-Item -ItemType Directory -Path $buildDir | Out-Null

$compilerSources = @(
    'Compiler/main.cpp',
    'Semantics/MethodLower.cpp',
    'Semantics/SymbolScopeBuilder.cpp',
    'Semantics/Resolver.cpp',
    'Semantics/Place.cpp',
    'Semantics/ReferenceChecker.cpp',
    'Semantics/ClosureAnalyser.cpp',
    'Semantics/TypeInterner.cpp',
    'Semantics/DeclTypeResolver.cpp',
    'Compiler/compiler.cpp',
    'BytecodeVM/vm.cpp',
    'Utils/NativeFunctionImpl.cpp',
    'Utils/utils.cpp',
    'Utils/FrontendJson.cpp',
    'Utils/PrettyAst.cpp',
    'Utils/SymbolPrinter.cpp',
    'Utils/DefaultVisitor.cpp',
    'Core/lexer.cpp',
    'Core/newParser.cpp',
    'Core/Ast.cpp',
    'Core/value.cpp',
    'CodegenIR/StringPool.cpp',
    'CodegenIR/IRBuilder.cpp',
    'SSA/SSABuilder.cpp',
    'MachineIR/MIRBuilder.cpp',
    'X86Codegen/x86Builder.cpp'
) | ForEach-Object { Join-Path $repoRoot $_ }

Push-Location $repoRoot
try {
    Write-Host 'Building native runtime...'
    & gcc -c $runtimeSource -o $runtimeObject
    if ($LASTEXITCODE -ne 0) { throw 'Failed to build the native runtime.' }

    Write-Host 'Building compiler...'
    $compilerFlags = @('-std=c++20')
    if ($Coverage) { $compilerFlags += @('-g', '-O0', '--coverage') }
    # Share the instrumented object so both executables contribute to its coverage.
    $borrowObject = Join-Path $buildDir 'kmyc-x86-tests-BorrowChecker.o'
    & g++ @compilerFlags -c (Join-Path $repoRoot 'Semantics/BorrowChecker.cpp') -o $borrowObject
    if ($LASTEXITCODE -ne 0) { throw 'Failed to build the borrow checker.' }
    & g++ @compilerFlags @compilerSources $borrowObject -o $compiler
    if ($LASTEXITCODE -ne 0) { throw 'Failed to build the compiler.' }

    $hirTest = Join-Path $buildDir 'borrow-checker-hir.exe'
    & g++ @compilerFlags (Join-Path $repoRoot 'tests/borrow_checker_hir.cpp') (Join-Path $repoRoot 'Semantics/Place.cpp') $borrowObject -o $hirTest
    if ($LASTEXITCODE -ne 0) { throw 'Failed to build the borrow checker HIR test.' }
    $hirStartInfo = [System.Diagnostics.ProcessStartInfo]::new($hirTest)
    $hirStartInfo.UseShellExecute = $false
    $hirStartInfo.CreateNoWindow = $true
    $hirStartInfo.RedirectStandardOutput = $true
    $hirStartInfo.RedirectStandardError = $true
    $probe = [System.Diagnostics.Process]::new()
    $probe.StartInfo = $hirStartInfo
    $previousErrorMode = [KmyTestErrorMode]::SetErrorMode(2)
    try {
        [void]$probe.Start()
        $hirOutput = $probe.StandardOutput.ReadToEndAsync()
        $hirError = $probe.StandardError.ReadToEndAsync()
        if (-not $probe.WaitForExit(5000)) {
            $probe.Kill()
            [void]$probe.WaitForExit(2000)
            throw 'Borrow checker HIR test timed out and was terminated.'
        }
        if ($probe.ExitCode -ne 0) {
            throw "Borrow checker HIR test failed: $($hirOutput.Result)`n$($hirError.Result)"
        }
    } finally {
        $probe.Dispose()
        [void][KmyTestErrorMode]::SetErrorMode($previousErrorMode)
    }
    Write-Host 'PASS borrow checker HIR return operand guard and field conflicts'

    $helpText = & $compiler --help | Out-String
    if (-not $helpText.Contains('2026 (c) KMY')) {
        throw 'Help output is missing the KMY copyright line.'
    }
    Write-Host 'PASS help banner'

    $debugSource = Join-Path $repoRoot 'tests/x86/debug_tokens.kmy'
    $previousErrorAction = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $debugText = (& $compiler $debugSource -d -asm --no-run -o (Join-Path $buildDir 'debug_tokens') 2>&1 | Out-String)
    }
    finally {
        $ErrorActionPreference = $previousErrorAction
    }
    if ($LASTEXITCODE -ne 0 -or
        -not $debugText.Contains('NullCoalesce') -or
        -not $debugText.Contains('Nullable') -or
        -not $debugText.Contains('ForceUnwrap') -or
        -not $debugText.Contains('Xor') -or
        -not $debugText.Contains('Parsed AST') -or
        -not $debugText.Contains('[Resolver] visit Let') -or
        -not $debugText.Contains('[Resolver] detail:')) {
        throw "Debug output failed: $debugText"
    }
    Write-Host 'PASS debug tokens and AST trace'

    $vmSource = Join-Path $repoRoot 'tests/x86/vm_smoke.kmy'
    foreach ($debugVm in @($false, $true)) {
        $vmStartInfo = [System.Diagnostics.ProcessStartInfo]::new()
        $vmStartInfo.FileName = $compiler
        $vmStartInfo.Arguments = '"' + $vmSource + '"' + $(if ($debugVm) { ' -d' } else { '' })
        $vmStartInfo.UseShellExecute = $false
        $vmStartInfo.CreateNoWindow = $true
        $vmStartInfo.RedirectStandardOutput = $true
        $vmStartInfo.RedirectStandardError = $true
        $vmProcess = [System.Diagnostics.Process]::new()
        $vmProcess.StartInfo = $vmStartInfo
        $previousErrorMode = [KmyTestErrorMode]::SetErrorMode(2)
        try {
            [void]$vmProcess.Start()
            $vmOutputTask = $vmProcess.StandardOutput.ReadToEndAsync()
            $vmErrorTask = $vmProcess.StandardError.ReadToEndAsync()
            if (-not $vmProcess.WaitForExit(5000)) {
                $vmProcess.Kill()
                [void]$vmProcess.WaitForExit(2000)
                throw 'VM smoke test timed out and was terminated.'
            }
            $vmOutput = [regex]::Replace($vmOutputTask.Result, [char]27 + '\[[0-9;]*m', '').Trim()
            $vmError = $vmErrorTask.Result
            if ($vmProcess.ExitCode -ne 0) {
                throw "VM smoke test failed: $vmOutput`n$vmError"
            }
            if ($debugVm) {
                if (-not $vmOutput.Contains('3') -or -not $vmError.Contains('[VM] detail:')) {
                    throw 'VM debug view lost the program result or retained diagnostics.'
                }
            } elseif ($vmOutput -ne '3') {
                throw "Normal VM output contains debug chatter: $vmOutput"
            }
        }
        finally {
            $vmProcess.Dispose()
            [void][KmyTestErrorMode]::SetErrorMode($previousErrorMode)
        }
    }
    Write-Host 'PASS VM program output and retained debug details'

    $tests = @(
        @{ Name = 'borrow_class'; Source = 'tests/x86/borrow_class.kmy'; Expected = 'tests/x86/borrow_class.expected' },
        @{ Name = 'borrow_store_raw_pointer'; Source = 'tests/x86/borrow_store_raw_pointer.kmy'; Expected = 'tests/x86/borrow_store_raw_pointer.expected'; CheckOwnership = $true },
        @{ Name = 'borrow_store_last_use'; Source = 'tests/x86/borrow_store_last_use.kmy'; Expected = 'tests/x86/borrow_store_last_use.expected'; CheckOwnership = $true },
        @{ Name = 'borrow_copy_readonly'; Source = 'tests/x86/borrow_copy_readonly.kmy'; Expected = 'tests/x86/borrow_copy_readonly.expected'; CheckOwnership = $true },
        @{ Name = 'borrow_move_exclusive'; Source = 'tests/x86/borrow_move_exclusive.kmy'; Expected = 'tests/x86/borrow_move_exclusive.expected'; CheckOwnership = $true },
        @{ Name = 'borrow_reinit_exclusive'; Source = 'tests/x86/borrow_reinit_exclusive.kmy'; Expected = 'tests/x86/borrow_reinit_exclusive.expected'; CheckOwnership = $true },
        @{ Name = 'borrow_copy_branch'; Source = 'tests/x86/borrow_copy_branch.kmy'; Expected = 'tests/x86/borrow_copy_branch.expected'; CheckOwnership = $true },
        @{ Name = 'borrow_move_call'; Source = 'tests/x86/borrow_move_call.kmy'; Expected = 'tests/x86/borrow_move_call.expected'; CheckOwnership = $true },
        @{ Name = 'control_flow'; Source = 'tests/x86/control_flow.kmy'; Expected = 'tests/x86/control_flow.expected' },
        @{ Name = 'closures'; Source = 'tests/x86/closures.kmy'; Expected = 'tests/x86/closures.expected' },
        @{ Name = 'aggregates'; Source = 'tests/x86/aggregates.kmy'; Expected = 'tests/x86/aggregates.expected' },
        @{ Name = 'arrays'; Source = 'tests/x86/arrays.kmy'; Expected = 'tests/x86/arrays.expected' },
        @{ Name = 'pointers'; Source = 'tests/x86/pointers.kmy'; Expected = 'tests/x86/pointers.expected' },
        @{ Name = 'pointers_nasty'; Source = 'tests/x86/pointers_nasty.kmy'; Expected = 'tests/x86/pointers_nasty.expected' },
        @{ Name = 'borrow_local'; Source = 'tests/x86/borrow_local.kmy'; Expected = 'tests/x86/borrow_local.expected' },
        @{ Name = 'borrow_rebind'; Source = 'tests/x86/borrow_rebind.kmy'; Expected = 'tests/x86/borrow_rebind.expected' },
        @{ Name = 'borrow_last_use_paths'; Source = 'tests/x86/borrow_last_use_paths.kmy'; Expected = 'tests/x86/borrow_last_use_paths.expected' },
        @{ Name = 'borrow_branch_local'; Source = 'tests/x86/borrow_branch_local.kmy'; Expected = 'tests/x86/borrow_branch_local.expected' },
        @{ Name = 'borrow_return_caller'; Source = 'tests/x86/borrow_return_caller.kmy'; Expected = 'tests/x86/borrow_return_caller.expected' },
        @{ Name = 'borrow_return_static'; Source = 'tests/x86/borrow_return_static.kmy'; Expected = 'tests/x86/borrow_return_static.expected' },
        @{ Name = 'borrow_return_static_or_param'; Source = 'tests/x86/borrow_return_static_or_param.kmy'; Expected = 'tests/x86/borrow_return_static_or_param.expected' },
        @{ Name = 'frame_slot_parameters'; Source = 'tests/x86/frame_slot_parameters.kmy'; Expected = 'tests/x86/frame_slot_parameters.expected' },
        @{ Name = 'frame_slot_recursion'; Source = 'tests/x86/frame_slot_recursion.kmy'; Expected = 'tests/x86/frame_slot_recursion.expected' },
        @{ Name = 'frame_slot_control_flow'; Source = 'tests/x86/frame_slot_control_flow.kmy'; Expected = 'tests/x86/frame_slot_control_flow.expected' },
        @{ Name = 'frame_slot_local_functions'; Source = 'tests/x86/frame_slot_local_functions.kmy'; Expected = 'tests/x86/frame_slot_local_functions.expected' },
        @{ Name = 'increment_decrement'; Source = 'tests/x86/increment_decrement.kmy'; Expected = 'tests/x86/increment_decrement.expected' },
        @{ Name = 'mutability'; Source = 'tests/x86/mutability.kmy'; Expected = 'tests/x86/mutability.expected' },
        @{ Name = 'malloc'; Source = 'tests/x86/malloc.kmy'; Expected = 'tests/x86/malloc.expected' },
        @{ Name = 'malloc_shadow'; Source = 'tests/x86/malloc_shadow.kmy'; Expected = 'tests/x86/malloc_shadow.expected' },
        @{ Name = 'free'; Source = 'tests/x86/free.kmy'; Expected = 'tests/x86/free.expected' },
        @{ Name = 'linux_abi'; Source = 'tests/x86/linux_abi.kmy'; Expected = 'tests/x86/linux_abi.expected' },
        @{ Name = 'dynamic_array'; Source = 'Examples/DynamicArray.kmy'; Expected = 'tests/x86/dynamic_array.expected' },
        @{ Name = 'data_structures'; Source = 'Examples/DataStructures.kmy'; Expected = 'tests/x86/data_structures.expected' },
        @{ Name = 'linked_list'; Source = 'Examples/LinkedList.kmy'; Expected = 'tests/x86/linked_list.expected' },
        @{ Name = 'kmy_lexer'; Source = 'Examples/KmyLexer.kmy'; Expected = 'tests/x86/kmy_lexer.expected' },
        @{ Name = 'kmy_parser'; Source = 'Examples/KmyParser.kmy'; Expected = 'tests/x86/kmy_parser.expected' },
        @{ Name = 'arraylist'; Source = 'Examples/ArrayList.kmy'; Expected = 'tests/x86/arraylist.expected' },
        @{ Name = 'string_int_hash_map'; Source = 'Examples/StringIntHashMap.kmy'; Expected = 'tests/x86/string_int_hash_map.expected' },
        @{ Name = 'conways_life'; Source = 'Examples/ConwaysLife.kmy'; Expected = 'tests/x86/conways_life.expected' },
        @{ Name = 'string_ops'; Source = 'Examples/StringOps.kmy'; Expected = 'tests/x86/string_ops.expected' },
        @{ Name = 'nullable_short_circuit'; Source = 'tests/x86/nullable_short_circuit.kmy'; Expected = 'tests/x86/nullable_short_circuit.expected' },
        @{ Name = 'file_io'; Source = 'Examples/FileIO.kmy'; Expected = 'tests/x86/file_io.expected' },
        @{ Name = 'enum_x86'; Source = 'Examples/EnumX86.kmy'; Expected = 'tests/x86/enum_x86.expected' },
        @{ Name = 'modules'; Source = 'tests/x86/modules/main.kmy'; Expected = 'tests/x86/modules.expected' },
        @{ Name = 'cross_module_class'; Source = 'tests/x86/modules/cross_class_main.kmy'; Expected = 'tests/x86/cross_module_class.expected' },
        @{ Name = 'stdlib_collections'; Source = 'tests/stdlib/collections.kmy'; Expected = 'tests/stdlib/collections.expected' },
        @{ Name = 'stdlib_maps'; Source = 'tests/stdlib/maps.kmy'; Expected = 'tests/stdlib/maps.expected' },
        @{ Name = 'stdlib_utilities'; Source = 'tests/stdlib/utilities.kmy'; Expected = 'tests/stdlib/utilities.expected' },
        @{ Name = 'stdlib_smoke'; Source = 'tests/stdlib/smoke.kmy'; Expected = 'tests/stdlib/smoke.expected' },
        @{ Name = 'module_showcase'; Source = 'Examples/ModuleShowcase/main.kmy'; Expected = 'tests/x86/module_showcase.expected' }
    )

    foreach ($test in $tests) {
        $source = Join-Path $repoRoot $test.Source
        $expectedPath = Join-Path $repoRoot $test.Expected
        $executable = Join-Path $buildDir ($test.Name + '.exe')

        Write-Host "Compiling $($test.Name)..."
        $compileArgs = @($source, '-asm', '-o', $executable)
        if ($test.CheckOwnership) { $compileArgs += '--check-ownership' }
        & $compiler @compileArgs *> $null
        if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $($test.Name)" }

        $startInfo = [System.Diagnostics.ProcessStartInfo]::new()
        $startInfo.FileName = $executable
        $startInfo.UseShellExecute = $false
        $startInfo.CreateNoWindow = $true
        $startInfo.RedirectStandardOutput = $true
        $startInfo.RedirectStandardError = $true
        $process = [System.Diagnostics.Process]::new()
        $process.StartInfo = $startInfo
        $previousErrorMode = [KmyTestErrorMode]::SetErrorMode(2)
        try {
            [void]$process.Start()
            $stdoutTask = $process.StandardOutput.ReadToEndAsync()
            $stderrTask = $process.StandardError.ReadToEndAsync()
            if (-not $process.WaitForExit(5000)) {
                $process.Kill()
                [void]$process.WaitForExit(2000)
                throw "Native program timed out and was terminated: $($test.Name)"
            }
            if ($process.ExitCode -ne 0) {
                throw "Native program crashed: $($test.Name)`n$($stderrTask.Result)"
            }
            $actual = ($stdoutTask.Result -replace "`r`n", "`n" -replace "`r", "`n").Trim()
        }
        finally {
            $process.Dispose()
            [void][KmyTestErrorMode]::SetErrorMode($previousErrorMode)
        }

        $expectedRaw = Get-Content -LiteralPath $expectedPath -Raw
        $expected = [string]($expectedRaw -join '')
        $expected = ($expected -replace "`r`n", "`n" -replace "`r", "`n").Trim()
        if ($actual -ne $expected) {
            throw "Output mismatch: $($test.Name)`nExpected:`n$expected`nActual:`n$actual"
        }

        if ($test.Name -eq 'kmy_parser') {
            $astPath = Join-Path $repoRoot 'build\kmy_parser_ast.txt'
            $ast = (Get-Content -LiteralPath $astPath -Raw).Trim()
            if ($ast -ne $expected) {
                throw "AST file mismatch: $astPath"
            }
        }

        Write-Host "PASS $($test.Name)"
    }

    $rejectedTests = @(
        @{ Name = 'borrow_class_conflict'; Source = 'tests/x86/borrow_class_conflict.kmy'; Diagnostic = 'Conflicting borrows of the same local.' },
        @{ Name = 'borrow_class_replace'; Source = 'tests/x86/borrow_class_replace.kmy'; Diagnostic = 'Overwrite of local when its reference is still there' },
        @{ Name = 'borrow_store_after_read'; Source = 'tests/x86/borrow_store_after_read.kmy'; Diagnostic = 'exclusive borrow is active' },
        @{ Name = 'borrow_store_after_write'; Source = 'tests/x86/borrow_store_after_write.kmy'; Diagnostic = 'Overwrite of local when its reference is still there' },
        @{ Name = 'borrow_store_after_borrow'; Source = 'tests/x86/borrow_store_after_borrow.kmy'; Diagnostic = 'Conflicting borrows of the same local.' },
        @{ Name = 'borrow_store_branch'; Source = 'tests/x86/borrow_store_branch.kmy'; Diagnostic = 'exclusive borrow is active' },
        @{ Name = 'borrow_store_back_edge'; Source = 'tests/x86/borrow_store_back_edge.kmy'; Diagnostic = 'exclusive borrow is active' },
        @{ Name = 'borrow_moved_local'; Source = 'tests/x86/borrow_moved_local.kmy'; Diagnostic = 'Use of moved value "a"'; CheckOwnership = $true },
        @{ Name = 'borrow_moved_assignment'; Source = 'tests/x86/borrow_moved_assignment.kmy'; Diagnostic = 'Use of moved value "a"'; CheckOwnership = $true },
        @{ Name = 'borrow_moved_call'; Source = 'tests/x86/borrow_moved_call.kmy'; Diagnostic = 'Use of moved value "a"'; CheckOwnership = $true },
        @{ Name = 'borrow_moved_twice'; Source = 'tests/x86/borrow_moved_twice.kmy'; Diagnostic = 'Use of moved value "a"'; CheckOwnership = $true },
        @{ Name = 'borrow_moved_branch'; Source = 'tests/x86/borrow_moved_branch.kmy'; Diagnostic = 'is not available on every control-flow path'; CheckOwnership = $true },
        @{ Name = 'borrow_moved_loop'; Source = 'tests/x86/borrow_moved_loop.kmy'; Diagnostic = 'is not available on every control-flow path'; CheckOwnership = $true },
        @{ Name = 'borrow_moved_argument_pair'; Source = 'tests/x86/borrow_moved_argument_pair.kmy'; Diagnostic = 'Use of moved value "a"'; CheckOwnership = $true },
        @{ Name = 'borrow_return_local'; Source = 'tests/x86/borrow_return_local.kmy'; Diagnostic = 'Returning reference to local is not allowed.' },
        @{ Name = 'borrow_return_alias'; Source = 'tests/x86/borrow_return_alias.kmy'; Diagnostic = 'Returning reference to local is not allowed.' },
        @{ Name = 'borrow_return_branch'; Source = 'tests/x86/borrow_return_branch.kmy'; Diagnostic = 'Returning reference to local is not allowed.' },
        @{ Name = 'borrow_return_loop'; Source = 'tests/x86/borrow_return_loop.kmy'; Diagnostic = 'Returning reference to local is not allowed.' },
        @{ Name = 'borrow_return_static_or_local'; Source = 'tests/x86/borrow_return_static_or_local.kmy'; Diagnostic = 'Returning reference to local is not allowed.' },
        @{ Name = 'borrow_mutable_global'; Source = 'tests/x86/borrow_mutable_global.kmy'; Diagnostic = 'Cannot borrow a mutable global' },
        @{ Name = 'borrow_overwrite_alias'; Source = 'tests/x86/borrow_overwrite_alias.kmy'; Diagnostic = 'Overwrite of local when its reference is still there' },
        @{ Name = 'borrow_overwrite_call'; Source = 'tests/x86/borrow_overwrite_call.kmy'; Diagnostic = 'Overwrite of local when its reference is still there' },
        @{ Name = 'borrow_static_or_param_write'; Source = 'tests/x86/borrow_static_or_param_write.kmy'; Diagnostic = 'Overwrite of local when its reference is still there' },
        @{ Name = 'borrow_overwrite_branch'; Source = 'tests/x86/borrow_overwrite_branch.kmy'; Diagnostic = 'Overwrite of local when its reference is still there' },
        @{ Name = 'borrow_overwrite_join_then'; Source = 'tests/x86/borrow_overwrite_join_then.kmy'; Diagnostic = 'Overwrite of local when its reference is still there' },
        @{ Name = 'borrow_overwrite_join_else'; Source = 'tests/x86/borrow_overwrite_join_else.kmy'; Diagnostic = 'Overwrite of local when its reference is still there' },
        @{ Name = 'borrow_overwrite_loop'; Source = 'tests/x86/borrow_overwrite_loop.kmy'; Diagnostic = 'Overwrite of local when its reference is still there' },
        @{ Name = 'borrow_write'; Source = 'tests/x86/borrow_write.kmy'; Diagnostic = 'Cannot write through a read-only reference.' },
        @{ Name = 'borrow_compound_write'; Source = 'tests/x86/borrow_compound_write.kmy'; Diagnostic = 'Cannot write through a read-only reference.' },
        @{ Name = 'borrow_increment'; Source = 'tests/x86/borrow_increment.kmy'; Diagnostic = 'Cannot write through a read-only reference.' },
        @{ Name = 'borrow_decrement'; Source = 'tests/x86/borrow_decrement.kmy'; Diagnostic = 'Cannot write through a read-only reference.' },
        @{ Name = 'borrow_index_write'; Source = 'tests/x86/borrow_index_write.kmy'; Diagnostic = 'Cannot write through a read-only reference.' },
        @{ Name = 'borrow_field_write'; Source = 'tests/x86/borrow_field_write.kmy'; Diagnostic = 'Cannot write through a read-only reference.' },
        @{ Name = 'borrow_rebind_immutable'; Source = 'tests/x86/borrow_rebind_immutable.kmy'; Diagnostic = 'Assignment to a constant variable "reference"' },
        @{ Name = 'malloc_wrong_arg'; Source = 'tests/x86/malloc_wrong_arg.kmy'; Diagnostic = 'Argument type mismatch.' },
        @{ Name = 'free_wrong_arg'; Source = 'tests/x86/free_wrong_arg.kmy'; Diagnostic = 'Argument type mismatch.' },
        @{ Name = 'malloc_opaque_deref'; Source = 'tests/x86/malloc_opaque_deref.kmy'; Diagnostic = 'Cannot dereference any*' }
        @{ Name = 'raw_address_non_lvalue'; Source = 'tests/x86/raw_address_non_lvalue.kmy'; Diagnostic = 'Address-of requires an lvalue operand.' }
        @{ Name = 'immutable_assignment'; Source = 'tests/x86/immutable_assignment.kmy'; Diagnostic = 'Assignment to a constant variable "answer"' }
        @{ Name = 'immutable_increment'; Source = 'tests/x86/immutable_increment.kmy'; Diagnostic = 'Increment/decrement of constant variable "answer"' }
        @{ Name = 'immutable_field_assignment'; Source = 'tests/x86/immutable_field_assignment.kmy'; Diagnostic = 'Assignment to a constant field "value"' }
        @{ Name = 'immutable_parameter_assignment'; Source = 'tests/x86/immutable_parameter_assignment.kmy'; Diagnostic = 'Assignment to a constant variable "value"' }
        @{ Name = 'immutable_without_initializer'; Source = 'tests/x86/immutable_without_initializer.kmy'; Diagnostic = 'Uninit expr not yet.' }
        @{ Name = 'parser_missing_operand'; Source = 'tests/x86/parser_missing_operand.kmy'; Diagnostic = 'Unexpected token in expression' }
        @{ Name = 'module_import_cycle'; Source = 'tests/x86/modules/cycle_a.kmy'; Diagnostic = 'Circular import involving:' }
    )
    function Invoke-CompileProbe($test) {
        $source = Join-Path $repoRoot $test.Source
        # These cases intentionally write diagnostics to stderr. Keep PowerShell
        # from treating that expected output as a terminating script error.
        $previousErrorAction = $ErrorActionPreference
        $ErrorActionPreference = 'Continue'
        try {
            $compileArgs = @($source, '-asm', '--no-run', '-o', (Join-Path $buildDir $test.Name))
            if ($test.CheckOwnership) { $compileArgs += '--check-ownership' }
            $result = (& $compiler @compileArgs 2>&1 | Out-String)
            return @{ Code = $LASTEXITCODE; Text = $result }
        }
        finally {
            $ErrorActionPreference = $previousErrorAction
        }
    }
    foreach ($test in $rejectedTests) {
        $result = Invoke-CompileProbe $test
        if ($result.Code -ne 1 -or -not $result.Text.Contains($test.Diagnostic)) {
            throw "Expected compile error not found: $($test.Name)`n$($result.Text)"
        }
        Write-Host "PASS $($test.Name) (rejected)"
    }

}
finally {
    Pop-Location
    if ($Coverage) { Write-Host "Coverage artifacts: $buildDir" }
    if (-not $KeepArtifacts -and -not $Coverage -and (Test-Path -LiteralPath $buildDir)) {
        $resolvedRepoRoot = (Resolve-Path -LiteralPath $repoRoot).Path
        $resolvedBuildRoot = (Resolve-Path -LiteralPath $buildRoot).Path
        $resolvedBuildDir = (Resolve-Path -LiteralPath $buildDir).Path
        if ((Split-Path -Parent $resolvedBuildRoot) -ne (Join-Path $resolvedRepoRoot 'build') -or
            (Split-Path -Parent $resolvedBuildDir) -ne $resolvedBuildRoot) {
            throw "Refusing to remove unexpected test directory: $resolvedBuildDir"
        }
        Remove-Item -LiteralPath $buildDir -Recurse -Force
    }
}

Write-Host 'All x86 tests passed.'
