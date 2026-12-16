#include <iostream>

#include <catch2/catch_test_macros.hpp>
#include <boost/variant/get.hpp>

#include "Slic3r/Biz/Expr/Parser.hpp"
#include "Slic3r/Biz/Expr/Eval.hpp"

#include <cmath>

using namespace Slic3r::Biz::Expr;
using namespace Slic3r::Domain::Expr;

TEST_CASE("Expression eval")
{
    Parser p;
    Eval e;
    Value v;

    const auto eval = [&](const char* source, const ValueMap& extra_vars = {}) {
        return e.eval(p.parse(source), extra_vars);
    };

    SECTION("Constant")
    {
        v = eval("123456789");
        double w = boost::get<double>(v);
        REQUIRE(w == 123456789);
    }

    SECTION("Arithmetic ops")
    {
        v = eval("2 + 3 * 4");
        REQUIRE(boost::get<double>(v) == 14);
        v = eval("2 - 3 / 4");
        REQUIRE(boost::get<double>(v) == 1.25f);
    }

    e.set_var("number", "321321890");
    e.set_var("not_number", "321321890x");
    SECTION("Regex ops")
    {
        try {
            v = eval("/^\\d+$/");
            REQUIRE(boost::get<RegEx>(v).source() == "^\\d+$");

            v = eval("number =~ /^\\d+$/");
            REQUIRE(boost::get<bool>(v) == true);

            v = eval("not_number =~ /\\d+/");
            REQUIRE(boost::get<bool>(v) == false);

            v = eval("not_number !~ /\\d+/");
            REQUIRE(boost::get<bool>(v) == true);

            v = eval("number !~ /\\d+/");
            REQUIRE(boost::get<bool>(v) == false);
        } catch (const std::exception& e) {
            std::cerr << e.what() << std::endl;
            FAIL(e.what());
        }
    }

    SECTION("Logic ops")
    {
        e.set_var("name", "abc");
        v = eval("name == \"abc\"");
        REQUIRE(boost::get<bool>(v) == true);

        v = eval("name == \"abcd\"");
        REQUIRE(boost::get<bool>(v) == false);

        e.set_var("name", "abcd");
        v = eval("name == \"abc\"");
        REQUIRE(boost::get<bool>(v) == false);
        e.set_var("printer.tool_count", double{1});
        v = eval("printer.tool_count == 1");
        REQUIRE(boost::get<bool>(v) == true);
        e.set_var("tool.nozzle_diameter", 0.4);
        e.set_var("tool.high_flow_nozzle", true);
        v = eval("tool.nozzle_diameter == 0.4");
        REQUIRE(boost::get<bool>(v) == true);
        v = eval("tool.nozzle_diameter <= 0.4");
        REQUIRE(boost::get<bool>(v) == true);
        v = eval("tool.nozzle_diameter <= 0.3");
        REQUIRE(boost::get<bool>(v) == false);
        v = eval("tool.nozzle_diameter > 0.4");
        REQUIRE(boost::get<bool>(v) == false);
        v = eval("tool.nozzle_diameter >= 0.4");
        REQUIRE(boost::get<bool>(v) == true);
        v = eval("tool.nozzle_diameter >= 0.41");
        REQUIRE(boost::get<bool>(v) == false);
        v = eval("tool.nozzle_diameter != 0.4");
        REQUIRE(boost::get<bool>(v) == false);

        v = eval("tool.nozzle_diameter <= 0.4 and tool.high_flow_nozzle");
        REQUIRE(boost::get<bool>(v) == true);
        v = eval("tool.nozzle_diameter <= 0.3 or tool.high_flow_nozzle");
        REQUIRE(boost::get<bool>(v) == true);
        v = eval("not (tool.nozzle_diameter < 0.4 or tool.high_flow_nozzle)");
        REQUIRE(boost::get<bool>(v) == false);
    }

    std::function min = [](double x, double y) -> double { return std::min(x, y); };
    e.reg_function("min", min);

    SECTION("Function call")
    {
        v = eval("min(42, 10)");
        REQUIRE(boost::get<double>(v) == 10);
        v = eval("min(42, 10) == 10");
        REQUIRE(boost::get<bool>(v) == true);
    }

}

TEST_CASE("Expression eval over lists", "[expr]")
{
    Parser p;
    Eval e;

    const std::vector<ValueMap> items{
        {{"a", 1.0}, {"flag", false}},
        {{"a", 2.0}, {"flag", true}},
        {{"a", 3.0}, {"flag", true}},
    };
    const std::vector<ValueMap> no_items;
    const std::vector<ValueMap> boxes{
        {{"a", 10.0}, {"b", 1.0}},
        {{"a", 20.0}, {"b", 2.0}},
    };

    const NamedScopeLists lists{{"item", items}, {"none", no_items}, {"box", boxes}};

    const auto eval = [&](const char* source, const ValueMap& extra_vars = {}) {
        return e.eval(p.parse(source), extra_vars, lists);
    };
    const auto eval_bool = [&](const char* source, const ValueMap& extra_vars = {}) {
        return boost::get<bool>(eval(source, extra_vars));
    };

    SECTION("True when some element fulfils the expression")
    {
        REQUIRE(eval_bool("any_item(a == 1)") == true);
        REQUIRE(eval_bool("any_item(a == 3)") == true);
        REQUIRE(eval_bool("any_item(a == 2 and flag)") == true);
    }

    SECTION("False when no element fulfils the expression")
    {
        REQUIRE(eval_bool("any_item(a == 4)") == false);
        // Each part is true for some element, but never both for the same one.
        REQUIRE(eval_bool("any_item(a == 1 and flag)") == false);
        REQUIRE(eval_bool("any_item(a == 1) and any_item(flag)") == true);
    }

    SECTION("False for an empty list")
    {
        REQUIRE(eval_bool("any_none(true)") == false);
        REQUIRE(eval_bool("not any_none(true)") == true);
        // The expression is not evaluated at all, so nothing in it can fail.
        REQUIRE(eval_bool("any_none(unknown_variable == 1)") == false);
    }

    SECTION("Stops at the first element that gives true")
    {
        int calls = 0;
        std::function is_two = [&calls](double v) -> bool {
            ++calls;
            return v == 2;
        };
        e.reg_function("is_two", is_two);

        REQUIRE(eval_bool("any_item(is_two(a))") == true);
        REQUIRE(calls == 2);
    }

    SECTION("Element variable hides an outside variable of the same name")
    {
        e.set_var("a", 100.0);
        REQUIRE(eval_bool("a == 100") == true);
        REQUIRE(eval_bool("any_item(a == 100)") == false);
        REQUIRE(eval_bool("any_item(a == 1)") == true);
        // Outside of the call the name means the outside variable again.
        REQUIRE(eval_bool("any_item(a == 1) and a == 100") == true);

        // The same holds for the variables passed with the call.
        REQUIRE(eval_bool("any_item(a == 200)", {{"a", 200.0}}) == false);
        REQUIRE(eval_bool("any_item(a == 3) and a == 200", {{"a", 200.0}}) == true);
    }

    SECTION("Outside variables stay visible")
    {
        e.set_var("base", 2.0);
        REQUIRE(eval_bool("any_item(a == base)") == true);
        REQUIRE(eval_bool("any_item(a == base + extra)", {{"extra", 1.0}}) == true);
        REQUIRE(eval_bool("any_item(a == base + extra)", {{"extra", 5.0}}) == false);
    }

    SECTION("Nested calls")
    {
        // `flag` comes from the outer element, `b` from the inner one.
        REQUIRE(eval_bool("any_item(flag and any_box(b == 2))") == true);
        REQUIRE(eval_bool("any_item(not flag and any_box(b == 3))") == false);
        // `a` is in both elements: the innermost one wins.
        REQUIRE(eval_bool("any_item(any_box(a == 20))") == true);
        REQUIRE(eval_bool("any_item(any_box(a == 1))") == false);
        // After the inner call the outer element is back.
        REQUIRE(eval_bool("any_item(any_box(a == 20) and a == 3)") == true);
        // The same list can be used on both levels.
        REQUIRE(eval_bool("any_item(a == 1 and any_item(a == 3))") == true);
    }

    SECTION("Wrong use is an EvalError")
    {
        // No argument, two arguments.
        REQUIRE_THROWS_AS(eval("any_item()"), EvalError);
        REQUIRE_THROWS_AS(eval("any_item(a == 1, a == 2)"), EvalError);
        // The number of arguments is checked for an empty list as well.
        REQUIRE_THROWS_AS(eval("any_none()"), EvalError);
        // The argument has to give a bool.
        REQUIRE_THROWS_AS(eval("any_item(a)"), EvalError);
        REQUIRE_THROWS_AS(eval("any_item(a + 1)"), EvalError);
        // A list of this name was not passed.
        REQUIRE_THROWS_AS(eval("any_thing(a == 1)"), EvalError);
        // An element variable does not exist outside of the call.
        REQUIRE_THROWS_AS(eval("flag"), EvalError);
        REQUIRE_THROWS_AS(eval("any_item(a == 1) and flag"), EvalError);
    }

    SECTION("Without lists nothing changes")
    {
        e.set_var("a", 1.0);

        // No list was passed: the name is an ordinary, unknown function.
        REQUIRE_THROWS_AS(e.eval(p.parse("any_item(a == 1)")), EvalError);
        REQUIRE_THROWS_AS(e.eval(p.parse("any_item(a == 1)"), {{"a", 1.0}}), EvalError);

        // A function whose name starts with "any_" is called as any other function,
        // unless a list of that name was passed.
        std::function any_positive = [](double x, double y) -> bool { return x > 0 || y > 0; };
        e.reg_function("any_positive", any_positive);
        REQUIRE(boost::get<bool>(e.eval(p.parse("any_positive(a, -1)"))) == true);
        REQUIRE(boost::get<bool>(e.eval(p.parse("any_positive(0 - a, -1)"))) == false);
        REQUIRE(eval_bool("any_positive(a, -1) and any_item(a == 3)") == true);
    }
}
