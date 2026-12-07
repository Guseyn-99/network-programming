find_package(Threads REQUIRED)

add_executable(http_server server.cpp)
target_link_libraries(http_server PRIVATE tcp_socket Threads::Threads)

add_custom_command(TARGET http_server POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/files"
        "$<TARGET_FILE_DIR:http_server>"
)
