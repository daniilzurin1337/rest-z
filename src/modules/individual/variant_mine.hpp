#pragma once
// ============================================================================
// ВАРИАНТ: система расчёта операционного рычага и его влияния на прибыль.
// Курсовая работа по дисциплине «Программирование», Журин Д. Р., УИБО-04-25.
//
// Предприятие выпускает один вид продукции. Известны цена единицы P,
// переменные затраты на единицу V, постоянные затраты за период F и объём
// продаж Q. Модуль считает маржинальный доход, операционную прибыль EBIT,
// силу операционного рычага DOL = МД / EBIT, точку безубыточности и запас
// финансовой прочности, а дальше — в зависимости от режима mode:
//   1 — только показатели;
//   2 — прогноз прибыли при изменении объёма продаж на sales_change %;
//   3 — таблица чувствительности прибыли от −range до +range с шагом step;
//   4 — сравнение с другой структурой затрат (alternative) и точка
//       безразличия, в которой прибыль обоих вариантов одинакова.
//
// Пример запроса:
//   {"mode":2,"price":500,"variable_cost":300,"fixed_costs":1500000,
//    "volume":10000,"sales_change":10}
//
// Деньги внутри модуля хранятся в копейках (long long), проценты изменения
// объёма — в десятых долях процента. Вещественные числа используются только
// при разборе JSON, поэтому итог не зависит от погрешностей double.
//
// ВАЖНО: имя namespace должно остаться TaskVariant — так работает task.hpp.
// ============================================================================

#include <string>
#include <vector>
#include <utility>
#include <cmath>
#include <cctype>
#include "../../json.hpp"

namespace TaskVariant {

    // ------------------------------------------------------------------------
    // Константы варианта.
    // ------------------------------------------------------------------------
    const long long MAX_PRICE_KOP  = 10000000LL;      // цена и V: до 100 000 руб.
    const long long MAX_FIXED_KOP  = 100000000000LL;  // F: до 1 000 000 000 руб.
    const long long MAX_VOLUME     = 1000000LL;       // Q: до 1 000 000 шт.
    const long long MIN_CHANGE_10  = -1000;           // −100,0 % (в десятых долях)
    const long long MAX_CHANGE_10  = 10000;           // +1000,0 %
    const int       MAX_STEP       = 50;              // шаг таблицы, %
    const int       MAX_RANGE      = 100;             // край таблицы, %
    const int       MAX_ROWS       = 41;              // строк в таблице
    const int       MAX_DEPTH      = 16;              // вложенность JSON
    const size_t    MAX_ITEMS      = 64;              // полей объекта / элементов массива

    // Имя поля для текста ошибки: управляющие символы заменяются на '?',
    // длина ограничена 40 байтами (без разрыва символа UTF-8). Иначе запрос
    // с полем "\b" или с именем в мегабайт вернулся бы в ответе как есть.
    inline std::string safeName(const std::string& s) {
        std::string out;
        for (char ch : s) {
            unsigned char c = static_cast<unsigned char>(ch);
            out += (c < 0x20 || c == 0x7f) ? '?' : ch;
        }
        if (out.size() > 40) {
            size_t n = 40;
            while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) --n;
            out = out.substr(0, n) + "...";
        }
        return out;
    }

    // ------------------------------------------------------------------------
    // Разбор JSON: дерево значений и рекурсивный разборщик.
    // ------------------------------------------------------------------------
    struct JsonValue {
        enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
        double number = 0;
        std::string text;
        std::vector<JsonValue> items;                              // массив
        std::vector<std::pair<std::string, JsonValue>> fields;     // объект

        const JsonValue* get(const std::string& key) const {
            for (const auto& f : fields)
                if (f.first == key) return &f.second;
            return nullptr;
        }
    };

    class JsonReader {
    public:
        explicit JsonReader(const std::string& s) : s_(s) {}

        // Разбирает весь текст; при ошибке возвращает false и текст в error.
        bool read(JsonValue& out, std::string& error) {
            spaces();
            if (!value(out, 0)) { error = err_; return false; }
            spaces();
            if (pos_ != s_.size()) { error = at("extra characters after JSON value"); return false; }
            return true;
        }

    private:
        const std::string& s_;
        size_t pos_ = 0;
        std::string err_;

        std::string at(const std::string& what) const {
            return what + " at position " + std::to_string(pos_ + 1);
        }
        bool fail(const std::string& what) { err_ = at(what); return false; }
        void spaces() {
            while (pos_ < s_.size() &&
                   (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r'))
                ++pos_;
        }
        bool word(const char* w) {
            size_t n = 0;
            while (w[n]) ++n;
            if (s_.compare(pos_, n, w) != 0) return false;
            pos_ += n;
            return true;
        }

        bool value(JsonValue& v, int depth) {
            if (depth > MAX_DEPTH) return fail("JSON is nested too deeply");
            if (pos_ >= s_.size()) return fail("unexpected end of JSON");
            char c = s_[pos_];
            switch (c) {
                case '{': return object(v, depth);
                case '[': return array(v, depth);
                case '"': v.kind = JsonValue::String; return string(v.text);
                case 't': if (word("true"))  { v.kind = JsonValue::Bool; v.number = 1; return true; } break;
                case 'f': if (word("false")) { v.kind = JsonValue::Bool; v.number = 0; return true; } break;
                case 'n': if (word("null"))  { v.kind = JsonValue::Null; return true; } break;
                default:
                    if (c == '-' || (c >= '0' && c <= '9')) return number(v);
            }
            return fail("unexpected character");
        }

        bool object(JsonValue& v, int depth) {
            v.kind = JsonValue::Object;
            ++pos_;
            spaces();
            if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
            while (true) {
                spaces();
                if (pos_ >= s_.size() || s_[pos_] != '"') return fail("field name expected");
                if (v.fields.size() >= MAX_ITEMS) return fail("too many fields in object");
                std::string key;
                if (!string(key)) return false;
                if (v.get(key)) return fail("duplicate field '" + safeName(key) + "'");
                spaces();
                if (pos_ >= s_.size() || s_[pos_] != ':') return fail("':' expected");
                ++pos_;
                spaces();
                JsonValue item;
                if (!value(item, depth + 1)) return false;
                v.fields.push_back(std::make_pair(key, item));
                spaces();
                if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
                if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
                return fail("',' or '}' expected");
            }
        }

        bool array(JsonValue& v, int depth) {
            v.kind = JsonValue::Array;
            ++pos_;
            spaces();
            if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
            while (true) {
                spaces();
                if (v.items.size() >= MAX_ITEMS) return fail("too many items in array");
                JsonValue item;
                if (!value(item, depth + 1)) return false;
                v.items.push_back(item);
                spaces();
                if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
                if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
                return fail("',' or ']' expected");
            }
        }

        bool string(std::string& out) {
            ++pos_;                                   // открывающая кавычка
            out.clear();
            while (pos_ < s_.size()) {
                unsigned char c = static_cast<unsigned char>(s_[pos_++]);
                if (c == '"') return true;
                if (c < 0x20) return fail("control character in string");
                if (c != '\\') { out += static_cast<char>(c); continue; }
                if (pos_ >= s_.size()) break;
                char e = s_[pos_++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        // имена полей варианта латинские, поэтому \uXXXX
                        // достаточно принять как символ-заменитель
                        for (int k = 0; k < 4; ++k) {
                            if (pos_ >= s_.size() || !std::isxdigit(static_cast<unsigned char>(s_[pos_])))
                                return fail("invalid \\u escape");
                            ++pos_;
                        }
                        out += '?';
                        break;
                    }
                    default: return fail("invalid escape sequence");
                }
            }
            return fail("unterminated string");
        }

        bool number(JsonValue& v) {
            size_t start = pos_;
            if (s_[pos_] == '-') ++pos_;
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return fail("invalid number");
            if (s_[pos_] == '0') ++pos_;
            else while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
            if (pos_ < s_.size() && s_[pos_] == '.') {
                ++pos_;
                if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return fail("invalid number");
                while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
            }
            if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
                ++pos_;
                if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
                if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return fail("invalid number");
                while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
            }
            // разбор вручную, чтобы не зависеть от локали (десятичная точка)
            const std::string t = s_.substr(start, pos_ - start);
            double mant = 0, scale = 1;
            int exp10 = 0;
            size_t i = 0;
            bool neg = false, dot = false;
            if (t[i] == '-') { neg = true; ++i; }
            for (; i < t.size() && t[i] != 'e' && t[i] != 'E'; ++i) {
                if (t[i] == '.') { dot = true; continue; }
                mant = mant * 10 + (t[i] - '0');
                if (dot) scale *= 10;
            }
            if (i < t.size()) {
                ++i;
                bool eneg = false;
                if (t[i] == '+' || t[i] == '-') { eneg = (t[i] == '-'); ++i; }
                for (; i < t.size(); ++i) {
                    if (exp10 < 1000) exp10 = exp10 * 10 + (t[i] - '0');
                }
                if (eneg) exp10 = -exp10;
            }
            double d = mant / scale * std::pow(10.0, exp10);
            if (!std::isfinite(d)) return fail("number is out of range");
            v.kind = JsonValue::Number;
            v.number = neg ? -d : d;
            return true;
        }
    };

    // ------------------------------------------------------------------------
    // Структура входных данных. Соответствует полям JSON-запроса.
    // ------------------------------------------------------------------------
    struct Input {
        int       mode = 0;           // режим 1–4
        long long price = 0;          // P, коп.
        long long variable_cost = 0;  // V, коп.
        long long fixed_costs = 0;    // F, коп.
        long long volume = 0;         // Q, шт.
        long long change10 = 0;       // g, десятые доли процента (режим 2)
        int       step = 0;           // шаг таблицы, % (режим 3)
        int       range = 0;          // край таблицы, % (режим 3)
        long long alt_variable = 0;   // V альтернативы, коп. (режим 4)
        long long alt_fixed = 0;      // F альтернативы, коп. (режим 4)
        bool has_change = false, has_step = false, has_range = false, has_alt = false;
        std::string error;            // ошибка разбора; пусто — разбор удался
    };

    // Показатели одной структуры затрат.
    struct Indicators {
        long long revenue = 0;        // R = P · Q
        long long variable_total = 0; // V · Q
        long long margin = 0;         // МД = R − V · Q
        long long unit_margin = 0;    // P − V
        long long ebit = 0;           // EBIT = МД − F
        long long dol100 = 0;         // DOL в сотых долях (при EBIT ≠ 0)
        long long break_even_units = 0;
        long long break_even_revenue = 0;
        long long safety100 = 0;      // запас прочности в сотых долях %
        int status = 0;               // 1 — убыток, 2 — безубыточность, 3 — прибыль
        int risk = 0;                 // 0 — нет прибыли, 1–4 — уровень риска
    };

    struct Row {                      // строка таблицы чувствительности
        int change = 0;               // изменение объёма, %
        long long ebit = 0;
        long long change100 = 0;      // изменение прибыли, сотые доли %
    };

    // ------------------------------------------------------------------------
    // Структура выходных данных. Соответствует полям JSON-ответа.
    // ------------------------------------------------------------------------
    struct Output {
        int mode = 0;
        long long price = 0, variable_cost = 0, fixed_costs = 0, volume = 0;
        Indicators base;
        // режим 2
        long long change10 = 0, new_revenue = 0, new_ebit = 0, ebit_delta = 0;
        long long change100 = 0, dol_estimate100 = 0;
        // режим 3
        std::vector<Row> rows;
        // режим 4
        long long alt_variable = 0, alt_fixed = 0;
        Indicators alt;
        long long indifference = 0;   // точка безразличия, шт.; 0 — нет
    };

    // ------------------------------------------------------------------------
    // Арифметика в целых числах.
    // ------------------------------------------------------------------------
    // Деление с округлением до ближайшего (половина — от нуля).
    inline long long roundDiv(long long a, long long b) {
        if (b < 0) { a = -a; b = -b; }
        return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b);
    }

    // Деление с округлением вверх для неотрицательных a и положительных b.
    inline long long ceilDiv(long long a, long long b) {
        return (a + b - 1) / b;
    }

    // ------------------------------------------------------------------------
    // Чтение полей с проверкой типа.
    // ------------------------------------------------------------------------
    // Число с не более чем digits знаками после точки -> целое в 10^digits долях.
    // false — поле не число или знаков больше.
    inline bool toScaled(const JsonValue& v, int digits, long long& out) {
        if (v.kind != JsonValue::Number) return false;
        double scale = (digits == 2) ? 100.0 : (digits == 1 ? 10.0 : 1.0);
        double x = v.number * scale;
        if (std::fabs(x) > 9e15) return false;
        double r = std::floor(x + 0.5);
        if (std::fabs(x - r) > 1e-6 * (std::fabs(x) > 1 ? std::fabs(x) : 1)) return false;
        out = static_cast<long long>(r);
        return true;
    }

    // Целое поле: число без дробной части.
    inline bool toInt(const JsonValue& v, long long& out) {
        if (v.kind != JsonValue::Number) return false;
        if (std::fabs(v.number) > 1e15 || v.number != std::floor(v.number)) return false;
        out = static_cast<long long>(v.number);
        return true;
    }

    // Читает обязательное денежное поле объекта obj; prefix — для текста ошибки.
    inline bool readMoney(const JsonValue& obj, const std::string& key, const std::string& prefix,
                          long long& out, std::string& error) {
        const JsonValue* v = obj.get(key);
        if (!v) { error = prefix + key + " is required"; return false; }
        if (v->kind != JsonValue::Number) { error = prefix + key + " must be a number"; return false; }
        if (!toScaled(*v, 2, out)) { error = prefix + key + " must have at most 2 decimal places"; return false; }
        return true;
    }

    inline bool readInt(const JsonValue& obj, const std::string& key, long long& out, std::string& error) {
        const JsonValue* v = obj.get(key);
        if (!v) { error = key + " is required"; return false; }
        if (v->kind != JsonValue::Number) { error = key + " must be a number"; return false; }
        if (!toInt(*v, out)) { error = key + " must be an integer"; return false; }
        return true;
    }

    // ------------------------------------------------------------------------
    // Разбор JSON-тела запроса в Input. Диапазоны здесь не проверяются.
    // ------------------------------------------------------------------------
    inline Input parse(const std::string& body) {
        Input in;
        JsonValue root;
        std::string e;
        if (!JsonReader(body).read(root, e)) { in.error = "invalid JSON: " + e; return in; }
        if (root.kind != JsonValue::Object) { in.error = "request body must be a JSON object"; return in; }

        static const char* known[] = {"mode", "price", "variable_cost", "fixed_costs", "volume",
                                      "sales_change", "step", "range", "alternative"};
        for (const auto& f : root.fields) {
            bool ok = false;
            for (const char* k : known) if (f.first == k) ok = true;
            if (!ok) { in.error = "unknown field '" + safeName(f.first) + "'"; return in; }
        }

        long long mode = 0, volume = 0;
        if (!readInt(root, "mode", mode, in.error)) return in;
        in.mode = (mode >= -1000 && mode <= 1000) ? static_cast<int>(mode) : -1;
        if (!readMoney(root, "price", "", in.price, in.error)) return in;
        if (!readMoney(root, "variable_cost", "", in.variable_cost, in.error)) return in;
        if (!readMoney(root, "fixed_costs", "", in.fixed_costs, in.error)) return in;
        if (!readInt(root, "volume", volume, in.error)) return in;
        in.volume = volume;

        if (const JsonValue* v = root.get("sales_change")) {
            if (v->kind != JsonValue::Number) { in.error = "sales_change must be a number"; return in; }
            if (!toScaled(*v, 1, in.change10)) {
                in.error = "sales_change must have at most 1 decimal place";
                return in;
            }
            in.has_change = true;
        }
        long long t = 0;
        if (root.get("step")) {
            if (!readInt(root, "step", t, in.error)) return in;
            in.step = (t >= -1000 && t <= 1000) ? static_cast<int>(t) : -1;
            in.has_step = true;
        }
        if (root.get("range")) {
            if (!readInt(root, "range", t, in.error)) return in;
            in.range = (t >= -1000 && t <= 1000) ? static_cast<int>(t) : -1;
            in.has_range = true;
        }
        if (const JsonValue* a = root.get("alternative")) {
            if (a->kind != JsonValue::Object) { in.error = "alternative must be an object"; return in; }
            if (!readMoney(*a, "variable_cost", "alternative.", in.alt_variable, in.error)) return in;
            if (!readMoney(*a, "fixed_costs", "alternative.", in.alt_fixed, in.error)) return in;
            in.has_alt = true;
        }
        return in;
    }

    // ------------------------------------------------------------------------
    // Проверка входных данных. "" — данные верны, иначе текст первой ошибки.
    // ------------------------------------------------------------------------
    inline std::string validate(const Input& in) {
        if (!in.error.empty()) return in.error;
        if (in.mode < 1 || in.mode > 4) return "mode must be an integer in [1, 4]";
        if (in.price < 1 || in.price > MAX_PRICE_KOP)
            return "price must be in [0.01, 100000]";
        if (in.variable_cost < 0 || in.variable_cost > MAX_PRICE_KOP)
            return "variable_cost must be in [0, 100000]";
        if (in.variable_cost >= in.price)
            return "variable_cost must be less than price (otherwise there is no contribution margin)";
        if (in.fixed_costs < 0 || in.fixed_costs > MAX_FIXED_KOP)
            return "fixed_costs must be in [0, 1000000000]";
        if (in.volume < 1 || in.volume > MAX_VOLUME)
            return "volume must be an integer in [1, 1000000]";

        switch (in.mode) {
            case 2:
                if (!in.has_change) return "sales_change is required for mode 2";
                if (in.change10 < MIN_CHANGE_10 || in.change10 > MAX_CHANGE_10)
                    return "sales_change must be in [-100, 1000]";
                break;
            case 3:
                if (!in.has_step || !in.has_range) return "step and range are required for mode 3";
                if (in.step < 1 || in.step > MAX_STEP) return "step must be an integer in [1, 50]";
                if (in.range < 1 || in.range > MAX_RANGE) return "range must be an integer in [1, 100]";
                if (in.range % in.step != 0) return "range must be a multiple of step";
                if (2 * (in.range / in.step) + 1 > MAX_ROWS) return "table must have at most 41 rows";
                break;
            case 4:
                if (!in.has_alt) return "alternative is required for mode 4";
                if (in.alt_variable < 0 || in.alt_variable > MAX_PRICE_KOP)
                    return "alternative.variable_cost must be in [0, 100000]";
                if (in.alt_variable >= in.price)
                    return "alternative.variable_cost must be less than price";
                if (in.alt_fixed < 0 || in.alt_fixed > MAX_FIXED_KOP)
                    return "alternative.fixed_costs must be in [0, 1000000000]";
                if (in.alt_variable == in.variable_cost && in.alt_fixed == in.fixed_costs)
                    return "alternative must differ from the current cost structure";
                break;
            default:
                break;
        }
        return "";
    }

    // ------------------------------------------------------------------------
    // Расчёт.
    // ------------------------------------------------------------------------
    // Состояние: 1 — убыток, 2 — безубыточность, 3 — прибыль.
    inline int profitStatus(long long ebit) {
        if (ebit < 0) return 1;
        if (ebit == 0) return 2;
        return 3;
    }

    // Уровень операционного риска по DOL = МД / EBIT (сравнение без деления).
    inline int riskLevel(long long margin, long long ebit) {
        if (ebit <= 0) return 0;
        if (margin < 2 * ebit) return 1;   // DOL < 2
        if (margin < 4 * ebit) return 2;   // 2 ≤ DOL < 4
        if (margin < 8 * ebit) return 3;   // 4 ≤ DOL < 8
        return 4;                          // DOL ≥ 8
    }

    // Показатели при цене p, переменных затратах v, постоянных f и объёме q.
    inline Indicators indicators(long long p, long long v, long long f, long long q) {
        Indicators r;
        r.revenue = p * q;
        r.variable_total = v * q;
        r.margin = r.revenue - r.variable_total;
        r.unit_margin = p - v;
        r.ebit = r.margin - f;
        r.status = profitStatus(r.ebit);
        r.risk = riskLevel(r.margin, r.ebit);
        r.dol100 = (r.ebit != 0) ? roundDiv(r.margin * 100, r.ebit) : 0;
        r.break_even_units = ceilDiv(f, r.unit_margin);
        r.break_even_revenue = roundDiv(f * p, r.unit_margin);
        r.safety100 = (r.ebit > 0) ? roundDiv(r.ebit * 10000, r.margin) : 0;
        return r;
    }

    // Прибыль при изменении объёма на g десятых долей процента.
    inline long long forecastEbit(const Indicators& r, long long g10) {
        return r.ebit + roundDiv(r.margin * g10, 1000);
    }

    inline Output calculate(const Input& in) {
        Output out;
        out.mode = in.mode;
        out.price = in.price;
        out.variable_cost = in.variable_cost;
        out.fixed_costs = in.fixed_costs;
        out.volume = in.volume;
        out.base = indicators(in.price, in.variable_cost, in.fixed_costs, in.volume);
        const Indicators& b = out.base;

        switch (in.mode) {
            case 1:
                break;
            case 2:
                out.change10 = in.change10;
                out.new_revenue = b.revenue + roundDiv(b.revenue * in.change10, 1000);
                out.new_ebit = forecastEbit(b, in.change10);
                out.ebit_delta = out.new_ebit - b.ebit;
                if (b.ebit > 0) {
                    out.change100 = roundDiv(out.ebit_delta * 10000, b.ebit);
                    out.dol_estimate100 = roundDiv(b.margin * in.change10 * 10, b.ebit);
                }
                break;
            case 3:
                for (int g = -in.range; g <= in.range; g += in.step) {
                    Row row;
                    row.change = g;
                    row.ebit = forecastEbit(b, static_cast<long long>(g) * 10);
                    row.change100 = (b.ebit > 0) ? roundDiv((row.ebit - b.ebit) * 10000, b.ebit) : 0;
                    out.rows.push_back(row);
                }
                break;
            case 4:
                out.alt_variable = in.alt_variable;
                out.alt_fixed = in.alt_fixed;
                out.alt = indicators(in.price, in.alt_variable, in.alt_fixed, in.volume);
                // точка безразличия: (P − V1)·Q − F1 = (P − V2)·Q − F2
                if (in.alt_variable != in.variable_cost) {
                    long long num = in.alt_fixed - in.fixed_costs;
                    long long den = in.variable_cost - in.alt_variable;
                    if (den < 0) { num = -num; den = -den; }
                    out.indifference = (num > 0) ? ceilDiv(num, den) : 0;
                }
                break;
        }
        return out;
    }

    // ------------------------------------------------------------------------
    // Формирование JSON-ответа.
    // ------------------------------------------------------------------------
    // Целое в сотых долях -> JSON-число с двумя знаками: -12345 -> -123.45.
    inline std::string fixed2(long long x) {
        std::string sign = x < 0 ? "-" : "";
        if (x < 0) x = -x;
        std::string frac = std::to_string(x % 100);
        if (frac.size() < 2) frac = "0" + frac;
        return sign + std::to_string(x / 100) + "." + frac;
    }

    // Десятые доли -> JSON-число с одним знаком.
    inline std::string fixed1(long long x) {
        std::string sign = x < 0 ? "-" : "";
        if (x < 0) x = -x;
        return sign + std::to_string(x / 10) + "." + std::to_string(x % 10);
    }

    inline std::string modeName(int mode) {
        switch (mode) {
            case 1: return "indicators";
            case 2: return "forecast";
            case 3: return "sensitivity";
            case 4: return "cost_structure_comparison";
            default: return "unknown";
        }
    }

    inline std::string statusName(int status) {
        switch (status) {
            case 1: return "loss";
            case 2: return "break_even";
            default: return "profit";
        }
    }

    inline std::string riskName(int risk) {
        switch (risk) {
            case 1: return "low";
            case 2: return "moderate";
            case 3: return "high";
            case 4: return "critical";
            default: return "not_applicable";
        }
    }

    // Объект с показателями одной структуры затрат.
    inline std::string indicatorsJson(const Indicators& r) {
        JObj o;
        o.raw("revenue", fixed2(r.revenue));
        o.raw("variable_costs_total", fixed2(r.variable_total));
        o.raw("contribution_margin", fixed2(r.margin));
        o.raw("unit_margin", fixed2(r.unit_margin));
        o.raw("ebit", fixed2(r.ebit));
        o.str("status", statusName(r.status));
        if (r.ebit != 0) o.raw("dol", fixed2(r.dol100)); else o.null_("dol");
        o.str("risk", riskName(r.risk));
        o.int_("break_even_units", r.break_even_units);
        o.raw("break_even_revenue", fixed2(r.break_even_revenue));
        if (r.ebit > 0) o.raw("safety_margin_percent", fixed2(r.safety100));
        else o.null_("safety_margin_percent");
        return o.str();
    }

    inline std::string to_json(const Output& out) {
        JObj o;
        o.int_("mode", out.mode);
        o.str("mode_name", modeName(out.mode));
        JObj src;
        src.raw("price", fixed2(out.price));
        src.raw("variable_cost", fixed2(out.variable_cost));
        src.raw("fixed_costs", fixed2(out.fixed_costs));
        src.int_("volume", out.volume);
        o.raw("input", src.str());
        o.raw("indicators", indicatorsJson(out.base));

        switch (out.mode) {
            case 2: {
                JObj f;
                f.raw("sales_change_percent", fixed1(out.change10));
                f.raw("new_revenue", fixed2(out.new_revenue));
                f.raw("new_ebit", fixed2(out.new_ebit));
                f.raw("ebit_change", fixed2(out.ebit_delta));
                if (out.base.ebit > 0) {
                    f.raw("ebit_change_percent", fixed2(out.change100));
                    f.raw("dol_estimate_percent", fixed2(out.dol_estimate100));
                } else {
                    f.null_("ebit_change_percent");
                    f.null_("dol_estimate_percent");
                }
                o.raw("forecast", f.str());
                break;
            }
            case 3: {
                JArr a;
                for (const Row& r : out.rows) {
                    JObj row;
                    row.int_("sales_change_percent", r.change);
                    row.raw("ebit", fixed2(r.ebit));
                    if (out.base.ebit > 0) row.raw("ebit_change_percent", fixed2(r.change100));
                    else row.null_("ebit_change_percent");
                    a.add(row.str());
                }
                o.raw("sensitivity", a.str());
                break;
            }
            case 4: {
                JObj alt;
                alt.raw("variable_cost", fixed2(out.alt_variable));
                alt.raw("fixed_costs", fixed2(out.alt_fixed));
                alt.raw("indicators", indicatorsJson(out.alt));
                o.raw("alternative", alt.str());
                if (out.indifference > 0) o.int_("indifference_volume", out.indifference);
                else o.null_("indifference_volume");
                std::string better = "equal";
                if (out.alt.ebit > out.base.ebit) better = "alternative";
                else if (out.alt.ebit < out.base.ebit) better = "current";
                o.str("higher_ebit", better);
                break;
            }
            default:
                break;
        }
        return o.str();
    }

} // namespace TaskVariant
