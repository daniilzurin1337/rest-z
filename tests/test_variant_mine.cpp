// Модульные тесты variant_mine.hpp — расчёт операционного рычага.
// Тесты вызывают parse, validate, calculate и to_json напрямую, без сервера.
//
// Сборка и запуск из корня проекта:
//   Windows (Developer Command Prompt for VS):
//     cl /EHsc /utf-8 /I. /Fe:tests\test_variant_mine.exe tests\test_variant_mine.cpp
//     tests\test_variant_mine.exe
//   Linux:
//     g++ -std=c++17 -I. tests/test_variant_mine.cpp -o tests/test_variant_mine
//     ./tests/test_variant_mine
// Код возврата 0 — все проверки пройдены, 1 — есть ошибки.
// Вывод на английском (ASCII), чтобы в окне вывода Visual Studio и в журнале
// GitHub Actions на Windows он читался при любой кодовой странице консоли.

#include "src/modules/individual/variant_mine.hpp"
#include <iostream>
#include <string>

namespace {

int g_total = 0;
int g_failed = 0;

// Полный путь запроса: разбор, проверка, расчёт, ответ (или "ERROR: ...").
std::string run(const std::string& body) {
    TaskVariant::Input in = TaskVariant::parse(body);
    std::string err = TaskVariant::validate(in);
    if (!err.empty()) return "ERROR: " + err;
    return TaskVariant::to_json(TaskVariant::calculate(in));
}

// Проверка: в ответе есть фрагмент expected.
void check(const std::string& id, const std::string& body, const std::string& expected) {
    ++g_total;
    std::string got = run(body);
    if (got.find(expected) != std::string::npos) {
        std::cout << "[ OK ] " << id << "\n";
    } else {
        ++g_failed;
        std::cout << "[FAIL] " << id << "\n       expected: " << expected
                  << "\n       got:      " << got.substr(0, 240) << "\n";
    }
}

// Тело запроса с базовыми данными контрольного примера и добавкой extra.
std::string req(int mode, const std::string& extra = "",
                const std::string& price = "500", const std::string& v = "300",
                const std::string& f = "1500000", const std::string& q = "10000") {
    std::string s = "{\"mode\":" + std::to_string(mode) + ",\"price\":" + price +
                    ",\"variable_cost\":" + v + ",\"fixed_costs\":" + f + ",\"volume\":" + q;
    if (!extra.empty()) s += "," + extra;
    return s + "}";
}

}  // namespace

int main() {
    std::cout << "Unit tests for variant_mine.hpp (operating leverage)\n\n";

    // --- корректные данные: контрольный пример и все режимы
    check("T01 mode 1: EBIT", req(1), "\"ebit\":500000.00");
    check("T02 mode 1: DOL = 4", req(1), "\"dol\":4.00");
    check("T03 mode 1: break-even point", req(1), "\"break_even_units\":7500");
    check("T04 mode 1: safety margin", req(1), "\"safety_margin_percent\":25.00");
    check("T05 mode 1: risk high", req(1), "\"risk\":\"high\"");
    check("T06 mode 2: volume +10 %", req(2, "\"sales_change\":10"), "\"new_ebit\":700000.00");
    check("T07 mode 2: profit +40 %", req(2, "\"sales_change\":10"), "\"ebit_change_percent\":40.00");
    check("T08 mode 2: DOL x 10 %", req(2, "\"sales_change\":10"), "\"dol_estimate_percent\":40.00");
    check("T09 mode 2: -25 % gives break-even", req(2, "\"sales_change\":-25"), "\"new_ebit\":0.00");
    check("T10 mode 3: table +-20 %, step 10", req(3, "\"step\":10,\"range\":20"),
          "{\"sales_change_percent\":-20,\"ebit\":100000.00,\"ebit_change_percent\":-80.00}");
    check("T11 mode 4: indifference point", req(4, "\"alternative\":{\"variable_cost\":200,\"fixed_costs\":2200000}"),
          "\"indifference_volume\":7000");
    check("T12 mode 4: alternative is better", req(4, "\"alternative\":{\"variable_cost\":200,\"fixed_costs\":2200000}"),
          "\"higher_ebit\":\"alternative\"");

    // --- ветви состояния и уровня риска
    check("T13 loss: negative DOL", req(1, "", "500", "300", "2500000"), "\"status\":\"loss\"");
    check("T14 break-even: DOL = null", req(1, "", "500", "300", "2000000"), "\"dol\":null");
    check("T15 risk low (F = 0)", req(1, "", "500", "300", "0"), "\"risk\":\"low\"");
    check("T16 risk moderate", req(1, "", "500", "300", "1000000"), "\"risk\":\"moderate\"");
    check("T17 risk critical", req(1, "", "500", "300", "1900000"), "\"risk\":\"critical\"");
    check("T18 loss: no safety margin", req(1, "", "500", "300", "2500000"), "\"safety_margin_percent\":null");

    // --- граничные значения
    check("T19 price 0.01 accepted", req(1, "", "0.01", "0", "0", "1"), "\"revenue\":0.01");
    check("T20 price 100000 accepted", req(1, "", "100000", "0", "0", "1"), "\"revenue\":100000.00");
    check("T21 price 100000.01 rejected", req(1, "", "100000.01", "0", "0", "1"), "ERROR: price must be in [0.01, 100000]");
    check("T22 volume 1000000 accepted", req(1, "", "100000", "99999.99", "1000000000", "1000000"),
          "\"revenue\":100000000000.00");
    check("T23 volume 1000001 rejected", req(1, "", "500", "300", "0", "1000001"), "ERROR: volume must be an integer in [1, 1000000]");
    check("T24 sales_change = -100", req(2, "\"sales_change\":-100"), "\"new_revenue\":0.00");
    check("T25 sales_change = 1000.1 rejected", req(2, "\"sales_change\":1000.1"), "ERROR: sales_change must be in [-100, 1000]");
    check("T26 table of 41 rows (step 5, range 100)", req(3, "\"step\":5,\"range\":100"), "\"sales_change_percent\":100");
    check("T27 table of 51 rows rejected", req(3, "\"step\":4,\"range\":100"), "ERROR: table must have at most 41 rows");

    // --- неверные данные
    check("T28 empty body", "", "ERROR: invalid JSON");
    check("T29 not JSON", "hello", "ERROR: invalid JSON");
    check("T30 truncated JSON", "{\"mode\":1,", "ERROR: invalid JSON");
    check("T31 array instead of object", "[1,2]", "ERROR: request body must be a JSON object");
    check("T32 no mode field", "{\"price\":500,\"variable_cost\":300,\"fixed_costs\":0,\"volume\":1}", "ERROR: mode is required");
    check("T33 mode = 5", req(5), "ERROR: mode must be an integer in [1, 4]");
    check("T34 mode = 1.5", "{\"mode\":1.5,\"price\":500,\"variable_cost\":300,\"fixed_costs\":0,\"volume\":1}",
          "ERROR: mode must be an integer");
    check("T35 price as string", req(1, "", "\"500\""), "ERROR: price must be a number");
    check("T36 three decimal places", req(1, "", "500.005"), "ERROR: price must have at most 2 decimal places");
    check("T37 V = P", req(1, "", "500", "500"), "ERROR: variable_cost must be less than price");
    check("T38 negative fixed costs", req(1, "", "500", "300", "-1"), "ERROR: fixed_costs must be in [0, 1000000000]");
    check("T39 fractional volume", req(1, "", "500", "300", "0", "10.5"), "ERROR: volume must be an integer");
    check("T40 unknown field", req(1, "\"discount\":5"), "ERROR: unknown field 'discount'");
    check("T41 duplicate field", "{\"mode\":1,\"mode\":2}", "ERROR: invalid JSON: duplicate field 'mode'");

    // --- неполные данные для режимов
    check("T42 mode 2 without sales_change", req(2), "ERROR: sales_change is required for mode 2");
    check("T43 mode 3 without range", req(3, "\"step\":10"), "ERROR: step and range are required for mode 3");
    check("T44 range not a multiple of step", req(3, "\"step\":7,\"range\":20"), "ERROR: range must be a multiple of step");
    check("T45 mode 4 without alternative", req(4), "ERROR: alternative is required for mode 4");
    check("T46 alternative equals current", req(4, "\"alternative\":{\"variable_cost\":300,\"fixed_costs\":1500000}"),
          "ERROR: alternative must differ from the current cost structure");
    check("T47 JSON nesting > 16", std::string(40, '[') + std::string(40, ']'), "ERROR: invalid JSON: JSON is nested too deeply");
    check("T48 number 1e400", req(1, "", "1e400"), "ERROR: invalid JSON: number is out of range");
    check("T49 control character in field name", req(1, "\"a\\bb\":1"), "ERROR: unknown field 'a?b'");
    check("T50 field name longer than 40 bytes", req(1, "\"" + std::string(100, 'x') + "\":1"),
          "ERROR: unknown field '" + std::string(40, 'x') + "...'");
    {
        std::string many = "{";
        for (int i = 0; i < 100; ++i) many += (i ? ",\"k" : "\"k") + std::to_string(i) + "\":1";
        check("T51 object with 100 fields", many + "}", "ERROR: invalid JSON: too many fields in object");
    }

    std::cout << "\nTotal: " << g_total << ", passed: " << (g_total - g_failed)
              << ", failed: " << g_failed << "\n";
    return g_failed == 0 ? 0 : 1;
}
