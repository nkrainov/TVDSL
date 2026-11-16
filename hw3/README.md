Семантический анализ Funny: таблицы символов, области видимости, проверка и вывод типов, аннотированный AST

Сборка проекта

`
    cmake -S . -B build
    cmake --build build
`

Запуск примера (по ДКА для лексера и примеру кода выводит аннотированный AST и таблицу символов)
`
    ./build/main_ast data/dfa_min.txt example.funny --symbols
`

Запуск тестов (кейсы в sema_cases.hpp)
`
    ./build/sema_cases -v data/dfa_min.txt
`