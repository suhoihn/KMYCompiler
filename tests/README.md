# KMY regression tests

Run the native x86 suite from the repository root with Windows PowerShell.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\run-x86-tests.ps1
```

The suite checks exact program output and expected compile-time diagnostics. Borrow cases cover local returns, aliases, writable targets, last use before and after a write, branch joins, writes in the opposite arm from a borrow, and loop back edges. A direct HIR test exercises the guard against a malformed return operand. General cases include parsing, imports, closures, pointers, the VM, and nullable expressions.

Run the RC suite with PowerShell 7. It checks the production runtime directly and checks generated programs against exact allocation, retain, release, and free traces.

```powershell
pwsh -NoProfile -File .\tests\run-rc-tests.ps1 -Run -KeepGoing
```

Add `-RuntimeCoverage` to collect coverage for the RC runtime tests, including deterministic allocation failure and invalid-count guards. Use `gcov -b -n -f` on `rc-guard-runtime.gcno` in the printed RC artifact directory.

## Measuring compiler coverage

Pass `-Coverage` to the x86 runner to instrument the compiler with GCC and keep its `.gcno` and `.gcda` files. The runner prints the artifact directory. Use the matching `gcov` from your GCC installation.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\run-x86-tests.ps1 -Coverage
gcov -b -n .\build\x86-tests\<run-id>\kmyc-x86-tests-BorrowChecker.gcno
```

The instrumented `kmyc-x86-tests.exe` can also be passed to the RC suite with `-CompilerPath` to add its compiler executions to the same coverage data. Run the suites sequentially when collecting into the same directory.
