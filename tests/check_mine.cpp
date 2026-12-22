// Ручная проверка модуля variant_mine.hpp без сервера.
// Введите тело запроса JSON одной строкой — программа ответит так же, как
// сервер на POST /api/v1.1/works/calc-individual: код 200 и результат или
// код 400 и {"error": "..."}. Пустая строка пропускается, exit — выход.
//
// Пример ввода:
//   {"mode":1,"price":500,"variable_cost":300,"fixed_costs":1500000,"volume":10000}

#include "src/modules/individual/variant_mine.hpp"
#include <iostream>
#include <string>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    std::cout << "Проверка модуля variant_mine.hpp (операционный рычаг).\n"
                 "Введите JSON одной строкой, exit — выход.\n";
    std::string line;
    while (true) {
        std::cout << "\nзапрос> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "exit") break;
        if (line.empty()) continue;

        TaskVariant::Input in = TaskVariant::parse(line);
        std::string err = TaskVariant::validate(in);
        if (!err.empty()) {
            JObj o;
            o.str("error", err);
            std::cout << "400 " << o.str() << "\n";
        } else {
            std::cout << "200 " << TaskVariant::to_json(TaskVariant::calculate(in)) << "\n";
        }
    }
    return 0;
}
