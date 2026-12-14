Данный компилятор компилирует программу на Funny в jar-библиотеку:

```
prog.funny -> токены -> AST -> IR -> оптимизации -> Jasmin -> jasmin -> prog.class -> prog.jar
```

## Сборка

Для работы, кроме cmake и c++20, нужны JDK и Jasmin. При наличии зависимостей сборка такова:

```
cmake -S . -B build
cmake --build build
```

Указать нестандартное расположение jasmin можно так:

```
cmake -S . -B build -DFUNNY_JASMIN_CLASSPATH="/opt/jasmin.jar:/opt/cup.jar"
```

## Использование

```
./build/driver/funnyc prog.funny                 # -> Prog.jar (библиотека)
./build/driver/funnyc prog.funny -o out/app.jar  # другое имя jar
./build/driver/funnyc a.funny b.funny            # несколько файлов 
./build/driver/funnyc prog.funny --no-opt        # отключить оптимизации
./build/driver/funnyc prog.funny --opt=const,dce # только перечисленные проходы
./build/driver/funnyc prog.funny -S -o out/      # только исходник Jasmin, без класса и jar
./build/driver/funnyc prog.funny --emit-j        # сохранить <Class>.j рядом с jar
```

Коды возврата: 0 — успех, 1 — ошибка компиляции, 2 — неверные аргументы, недоступные файлы или инструменты.

Для запуска нужно явно передавать рантайм библиотеку вместе с скомпилированным кодом при запуске.


## 
## Тестирование

Тесты оформлены в виде запуска java проекта и запуск кода вместе с этим java проектом. Можно запускать тесты через ctest, можно запустить отдельно свой пример для личной проверки

```
// tests/src/main/java/FunnyModule.java
try (FunnyModule module = FunnyModule.load(new File("app.jar"), "Main")) {
    Object r = module.call("fact", 5);                 // int
    Object a = module.call("growarray");               // ImmutableIntArray
    int[] values = FunnyModule.array(a);               // [42, 0, 0, 17]
}
```

`FunnyRunner` — консольный исполнитель для проверки (в jar модуля не попадает):

```
gradle -p tests jar
java -cp tests/build/libs/funny-tests.jar:runtime/funny-runtime.jar:app.jar \
    FunnyRunner Main fact 5
```

В `ctest` исполнитель собирается Gradle-целью автоматически; нужен установленный `gradle`.

