Запуск

```
NuSMV model.smv
```

Сформулировано 6 свойств

Безопасность:
1. Состояния запроса и ответа не активны одновременно
   `AG !(request & response)`
2. После ack всегда следующее состояние idle
   `AG (response -> AX waiting)`
3. Следующее после idle - req
   `AG (waiting -> AX request)`
4. Error всегда ведет к error
   `AG (error -> AX error)`

Живость:
5. С ограничением слабой справедливости из req всегда есть путь в ack
   `FAIRNESS !(state = req)` + `AG (request -> AF response)`
6. Всегда есть путь в ack
   `EF response`