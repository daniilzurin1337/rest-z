cmake_minimum_required(VERSION 3.10)
project(rest_c_server VERSION 1.0)

# ----------------------------------------------------------------------------
# Стандарт C++17 (нужен для inline-переменных и structured bindings)
# ----------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ----------------------------------------------------------------------------
# Собираем все .cpp и .hpp файлы проекта
# ----------------------------------------------------------------------------
file(GLOB_RECURSE SOURCES "main.cpp" "src/**/*.hpp" "src/**/*.cpp")
add_executable(rest_server ${SOURCES})

# ----------------------------------------------------------------------------
# Многопоточность (используется httplib.h)
# ----------------------------------------------------------------------------
find_package(Threads REQUIRED)
target_link_libraries(rest_server PRIVATE Threads::Threads)

# ----------------------------------------------------------------------------
# Платформенные зависимости
# ----------------------------------------------------------------------------
if(WIN32)
    # Windows: сокеты линкуются отдельно
    target_link_libraries(rest_server PRIVATE ws2_32)
else()
    # Linux / macOS: системная SQLite
    find_package(SQLite3 REQUIRED)
    # До CMake 4.3 модуль FindSQLite3 создаёт цель SQLite::SQLite3,
    # имя SQLite3::SQLite3 появилось позже — берём то, что есть.
    if(TARGET SQLite3::SQLite3)
        target_link_libraries(rest_server PRIVATE SQLite3::SQLite3)
    else()
        target_link_libraries(rest_server PRIVATE SQLite::SQLite3)
    endif()
endif()

# ----------------------------------------------------------------------------
# Модульные тесты индивидуального модуля variant_mine.hpp (без запуска сервера)
# ----------------------------------------------------------------------------
add_executable(test_variant_mine tests/test_variant_mine.cpp)
target_include_directories(test_variant_mine PRIVATE ${CMAKE_SOURCE_DIR})
if(MSVC)
    target_compile_options(test_variant_mine PRIVATE /utf-8)
endif()

# Тесты запускаются сразу после сборки: если хоть одна проверка не прошла,
# сборка завершается ошибкой и это видно в окне вывода Visual Studio.
add_custom_command(TARGET test_variant_mine POST_BUILD
    COMMAND $<TARGET_FILE:test_variant_mine>
    COMMENT "Запуск модульных тестов variant_mine..."
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# Консоль для ручной проверки модуля: вводите любой JSON и смотрите ответ.
add_executable(check_mine tests/check_mine.cpp)
target_include_directories(check_mine PRIVATE ${CMAKE_SOURCE_DIR})
if(MSVC)
    target_compile_options(check_mine PRIVATE /utf-8)
endif()

enable_testing()
add_test(NAME variant_mine_unit COMMAND test_variant_mine)
