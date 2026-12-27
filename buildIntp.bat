del .\Interpreter\intp.exe
cls
g++ -std=c++20 .\Interpreter\main.cpp .\Interpreter\env.cpp .\Interpreter\repl.cpp .\Core\utils.cpp .\Core\lexer.cpp .\Core\newParser.cpp .\Core\Ast.cpp .\Core\value.cpp -o intp.exe
