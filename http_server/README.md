# ДЗ №5. HTTP-сервер текстовых файлов

Сервер принимает HTTP-запросы на 127.0.0.1:8080 и возвращает содержимое файлов .txt и .log. Путь считается относительно каталога http_server.exe. Для отсутствующего файла, каталога и других расширений возвращается статус `404 Not Found` с текстом об отсутствии файла.

## Сборка и запуск на Windows

Команды выполняются из корня репозитория в Developer PowerShell for VS 2022.

~~~powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug --target http_server
.\build\bin\Debug\http_server.exe
~~~

При сборке тестовая папка some_dir копируется рядом с исполняемым файлом. Для добавления своих файлов поместите их в build/bin/Debug либо добавьте в http_server/files и пересоберите программу.

## Проверка в браузере

| Адрес | Результат |
| --- | --- |
| http://127.0.0.1:8080/some_dir/file.txt | 200 OK, текст с кириллицей |
| http://127.0.0.1:8080/some_dir/server.log | 200 OK, содержимое журнала |
| http://127.0.0.1:8080/some_dir/blocked.html | 404 Not Found |
| http://127.0.0.1:8080/some_dir/missing.txt | 404 Not Found |
| http://127.0.0.1:8080/some_dir/ | 404 Not Found |

Статус ответа можно проверить в инструментах разработчика браузера на вкладке Network или командой curl.exe -i с нужным адресом.

## Код

- ExecutableDirectory определяет каталог исполняемого файла.
- FilePath проверяет расширение и ограничивает доступ каталогом сервера.
- HandleRequest открывает файл через std::ifstream и проверяет is_open.
- Response формирует строку статуса, заголовки и тело HTTP-ответа.
- HandleClient собирает заголовки запроса из TCP-потока и отправляет ответ.

Соединение закрывается после ответа. Для каждого клиента создаётся отдельный поток, поэтому открытое браузером дополнительное соединение не задерживает другие запросы.

## Linux

~~~bash
cmake -S . -B build
cmake --build build --target http_server
./build/bin/http_server
~~~

Файлы находятся рядом с сервером в build/bin. Остановка сервера — Ctrl+C.

Пример разбора HTTP-запроса и формирования ответа взят за основу из учебной ветки. [http_proto](https://github.com/worriedlemon/TOPCollege-SysNet/tree/ed67c0870067620db8b1bca7148d10a8bb921651/http_server)
