#include "core.hpp"
#include <cassert>
#include <iostream>
#include <limits>

using namespace edge;
int main() {
    assert(quote("q\"\\\n") == "\"q\\\"\\\\\\u000a\"");
    assert(number({}) == "null");
    assert(number(0) == "0");
    assert(number(std::numeric_limits<double>::infinity()) == "null");
    assert(parse_int("250", 250, 60000) == 250);
    for (auto text : {"1s", "-1", "0", "9999999999", ""}) {
        bool rejected = false;
        try { parse_int(text, 1, 1000); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }
    std::cout << "PASS core fields, escaping and argument bounds\n";
}
