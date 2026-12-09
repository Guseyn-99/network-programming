# TFTP-сервер. Загрузка файлов по WRQ

Сервер принимает файлы в режиме `octet` по UDP. Файлы сохраняются в `tftp_server/files`. Если `file.txt` уже есть, следующая копия сохраняется как `file_1.txt`. Скачивание по RRQ тоже поддерживается.

Сервер создаёт отдельный UDP-сокет для передачи. После WRQ он отправляет `ACK 0`, записывает каждый следующий блок DATA и отвечает ACK с тем же номером. Блок короче 512 байт завершает передачу. Если размер файла кратен 512 байт, последним приходит пустой блок DATA. При повторном DATA сервер подтверждает блок повторно, сохраняя одну копию принятых байтов. Незавершённый файл удаляется при тайм-ауте.

По умолчанию сервер слушает `127.0.0.1:6969`. Одновременно обрабатывается одна активная передача. В запросе передаётся имя файла без пути.

## Windows и Visual Studio 2022

В Developer PowerShell for VS 2022 из корня репозитория выполните:

~~~powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug --target server_tftp
.\build\bin\Debug\server_tftp.exe 69
~~~

Штатный клиент Windows использует UDP-порт 69. Команда из задания с параметрами `-m` и `-c` рассчитана на клиент Linux. Для установки клиента Windows выполните в PowerShell от имени администратора:

~~~powershell
Enable-WindowsOptionalFeature -Online -FeatureName TFTP
~~~

Оставьте сервер запущенным. Во втором окне PowerShell из корня репозитория проверьте две загрузки:

~~~powershell
Set-Content -LiteralPath "$env:TEMP\tftp-test.txt" -Value "TFTP test" -Encoding ascii
tftp.exe -i 127.0.0.1 put "$env:TEMP\tftp-test.txt" file.txt
tftp.exe -i 127.0.0.1 put "$env:TEMP\tftp-test.txt" file.txt
Get-ChildItem .\tftp_server\files
~~~

При первой проверке в папке появятся `file.txt` и `file_1.txt`. При повторной проверке сервер выберет следующие свободные имена.

## Linux

Из корня репозитория выполните:

~~~bash
cmake -S . -B build
cmake --build build --target server_tftp
./build/bin/server_tftp
~~~

В другом терминале выполните команды. Для проверки нужен клиент `tftp-hpa` или совместимый с ним.

~~~bash
printf 'TFTP test\n' > /tmp/tftp-test.txt
tftp -m octet 127.0.0.1 6969 -c put /tmp/tftp-test.txt file.txt
tftp -m octet 127.0.0.1 6969 -c put /tmp/tftp-test.txt file.txt
ls tftp_server/files
~~~

В основе решения формат пакетов и сценарий скачивания из учебного примера. [tftp_proto](https://github.com/worriedlemon/TOPCollege-SysNet/tree/1d0dea2629f8439eaa8f521797236a1da7d70bad/tftp_server)
