add_executable(support_server server.cpp)
target_link_libraries(support_server PRIVATE tcp_socket)

add_executable(support_client client.cpp)
target_link_libraries(support_client PRIVATE tcp_socket)
