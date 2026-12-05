// multi_select_tests.inc — the `multiselect:*` groups of run_tests.cpp:
// several tree rows or tabs selected at once (MultiSelect.h).

void testMultiSelect() {
    using namespace MultiSelect;
    using V = std::vector<std::string>;

    GROUP("multiselect:ordered");
    {
        // A Command-click adds after what was picked before, whatever its row.
        CHECK(ordered({"b"}, {"a", "b"}) == V({"b", "a"}));
        CHECK(ordered({"b", "a"}, {"a", "b", "c"}) == V({"b", "a", "c"}));
        // One taken out keeps the others' order.
        CHECK(ordered({"c", "a", "b"}, {"a", "b"}) == V({"a", "b"}));
        CHECK(ordered({"c", "a", "b"}, {"b", "c"}) == V({"c", "b"}));
        // A plain click starts again; a Shift-click's range is in row order.
        CHECK(ordered({"c", "a"}, {"d"}) == V({"d"}));
        CHECK(ordered({}, {"a", "b", "c"}) == V({"a", "b", "c"}));
        CHECK(ordered({"x"}, {}).empty());
        // Duplicates never come back twice.
        CHECK(ordered({"a", "a"}, {"a", "b", "b"}) == V({"a", "b"}));
    }

    GROUP("multiselect:acted-on");
    {
        const V sel = {"a", "b", "c"};
        CHECK(actedOn(sel, "b") == sel);        // a row of the selection: all of it
        CHECK(actedOn(sel, "z") == V({"z"}));   // another row: that one alone
        CHECK(actedOn(sel, "") == sel);         // a key: the selection
        CHECK(actedOn({}, "z") == V({"z"}));
        CHECK(actedOn({}, "").empty());
    }

    GROUP("multiselect:outermost");
    {
        CHECK(outermost({"/p/a", "/p/a/x.txt", "/p/b.txt"}) == V({"/p/a", "/p/b.txt"}));
        CHECK(outermost({"/p/a/x.txt", "/p/a"}) == V({"/p/a"}));
        // A name that only starts like the folder's is not inside it.
        CHECK(outermost({"/p/a", "/p/ab.txt"}) == V({"/p/a", "/p/ab.txt"}));
        CHECK(outermost({"/p/a", "/p/a"}) == V({"/p/a"}));
        CHECK(outermost({}).empty());
    }

    GROUP("multiselect:compare-pair");
    {
        Pair p = comparePair({"/p/new.txt", "/p/old.txt"});
        CHECK(p.ok && p.left == "/p/new.txt" && p.right == "/p/old.txt");
        p = comparePair({"/p/a", "/p/a", "/p/b"});   // the same one twice is one
        CHECK(p.ok && p.left == "/p/a" && p.right == "/p/b");
        p = comparePair({"/p/a"});
        CHECK(!p.ok && p.why.find("Select two files") == 0);
        p = comparePair({});
        CHECK(!p.ok && !p.why.empty());
        p = comparePair({"a", "b", "c"});
        CHECK(!p.ok && p.why.find("3 are selected") != std::string::npos);
        CHECK(!comparePair({"", "a"}).ok);
    }
}
