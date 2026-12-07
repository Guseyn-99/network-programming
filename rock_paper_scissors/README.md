# ДЗ №2. Камень, ножницы, бумага по TCP

Сервер принимает два подключения подряд и ждёт выбора обоих игроков. Клиенты отправляют число от 1 до 3 и ждут результата. После раунда сервер принимает следующую пару.

| Число | Жест |
| --- | --- |
| 1 | Камень |
| 2 | Бумага |
| 3 | Ножницы |

## Запуск на Windows

Из корня репозитория в Developer PowerShell for VS 2022 соберите программы.

~~~powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug --target rps_server rps_client
~~~

В одном окне запустите `.\build\bin\Debug\rps_server.exe`. В двух других запустите `.\build\bin\Debug\rps_client.exe` и введите жесты.

## Запуск на Linux

~~~bash
cmake -S . -B build
cmake --build build --target rps_server rps_client
~~~

Запустите `./build/bin/rps_server`, затем два экземпляра `./build/bin/rps_client` в отдельных терминалах.

Для игры по локальной сети передайте IPv4-адрес компьютера с сервером первым аргументом обеим программам. По умолчанию используется `127.0.0.1`. Порт сервера — `12346/TCP`.

## Проверка

| Ход первого | Ход второго | Ответ первому | Ответ второму |
| --- | --- | --- | --- |
| 1 | 3 | `You win.` | `You lose.` |
| 1 | 2 | `You lose.` | `You win.` |
| 2 | 2 | `Draw.` | `Draw.` |

[Скриншот игры на Windows](../screenshots/02_rps_windows.png)
