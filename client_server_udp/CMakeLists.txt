find_package(Threads REQUIRED)

add_library(udp_socket STATIC udp_socket.cpp)
target_include_directories(udp_socket PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(WIN32)
    target_link_libraries(udp_socket PUBLIC ws2_32)
endif()

add_executable(ttt_server server.cpp)
target_link_libraries(ttt_server PRIVATE udp_socket)

add_executable(ttt_client client.cpp)
target_link_libraries(ttt_client PRIVATE udp_socket Threads::Threads)
