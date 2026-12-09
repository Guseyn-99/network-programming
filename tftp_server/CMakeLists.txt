add_executable(server_tftp server.cpp)
target_link_libraries(server_tftp PRIVATE udp_socket)
target_compile_definitions(server_tftp PRIVATE "TFTP_FILES_DIR=u8\"${CMAKE_CURRENT_SOURCE_DIR}/files\"")

if(MSVC)
    target_compile_definitions(server_tftp PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
