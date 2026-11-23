Сборка

```
cmake -S . -B build
cmake --build build
```

Запуск

```
./build/main_ir data/dfa_min.txt example.funny                  # IR до и после оптимизаций
./build/main_ir data/dfa_min.txt example.funny --cfg --liveness # + CFG и живость
./build/main_ir data/dfa_min.txt example.funny --igraph --coloring          # + граф конфликтов и раскраска
./build/main_ir data/dfa_min.txt example.funny --cfg-dot=out/cfg --igraph-dot=out/ig --no-ir-before --no-ir-after
./build/main_ir data/dfa_min.txt example.funny --run gcdIter 48 18          # исполнение до/после + сравнение
./build/main_ir data/dfa_min.txt example.funny --run findFirst 3,1,4,1,5 9  # массивы задаются через запятую
```

Тесты

```
./build/ir_cases -v data/dfa_min.txt    # IR/CFG/оптимизации/интерпретатор
./build/sema_cases -v data/dfa_min.txt  # регресс семантики из HW3
ctest --test-dir build
```

## Формат IR 

```
L:                                 метка
x := c                             константа: целая или true/false
x := y                             копирование
x := y op z                        бинарная op: + - * / == != < <= > >= and or
x := op y                          унарная op: - not
x := load a[i]                     чтение элемента (проверяет границы — аварийная)
x := update(a, i, y)               функциональное обновление: строит новый массив
if x goto L                        условный переход (одна цель; ложь — переход на следующую инструкцию)
goto L                             безусловный переход
x1, ..., xm := call f(a1, ..., an) вызов; аргументы уже вычислены, результаты связываются одновременно
return x1, ..., xm                 возврат (в Funny неявный: значения результатов в конце тела)
```


## Оптимизации и флаги

По умолчанию включены; управление:

```
--no-opt              отключить всё
--opt=const,simplify,cse,dce   включить только перечисленное
```

| Проход | Что делает |
| --- | --- |
| `const` | распространение констант, свёртка, упрощение ветвлений, удаление недостижимых блоков |
| `simplify` | `x+0`, `x-0`, `x*1`, `x*0`, `x/1`, `x-x`, сравнения одинаковых операндов, `not not x`, `- -x` |
| `cse` | локальное исключение общих подвыражений | 
| `dce` | удаление инструкций с мёртвым результатом |


## Структура

```
ir/        структуры IR
interp/    интерпретатор IR
opt/       проходы оптимизаций, метрики
regalloc/  граф конфликтов, жадная раскраска
tests/     ir_cases 
```
