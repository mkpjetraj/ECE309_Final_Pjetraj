// tests/final/test_final.cpp — YOUR TEST SUITE (spec §8).
//
// You need at least 20 tests. The 8 examples below are given and count:
//   Memory  (4): heap, lru, bst, ctx
//   Policy  (2): pol x2
//   Skills  (2): graph, index
// Write at least 12 more of your own, covering the list in spec §8.
// Name tests <area>_<what> with the areas heap, lru, bst, ctx, pol, graph,
// index, so the summary groups them.
//
//   ./build/test_final              run everything
//   ./build/test_final lru_         only tests whose names start with lru_
//   ./build/test_final =lru_evicts_least_recently_used    one test, exactly
//   ./build/test_final --list       list test names
//
// If a sanitizer error (ASan/UBSan) aborts the run, the tests after it do
// not run: rerun the failing test alone with =its_name and read the FIRST
// stack frame that is in your own file.
//
// CHECK_EQ(a, b) prints both values when it fails (vectors too), so prefer
// it over CHECK(a == b).
//
// Helpers you can use (tests/test_helpers.h): TempDir, write_text,
// write_skill, FixedPolicy, ScriptedConfirmer, LinesInput, StringOutput,
// parse_ok, args1. ManualClock is in policy/policy.h.

#include "../mini_test.h"
#include "../test_helpers.h"

#include "memory/context_builder.h"
#include "memory/memory_index.h"
#include "memory/memory_store.h"
#include "policy/policies.h"
#include "policy/policy_chain.h"
#include "skills/dep_graph.h"
#include "skills/skill_catalog.h"
#include "skills/skill_index.h"
#include "util/lru_cache.h"
#include "util/min_heap.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// =========================================================================
// Memory — 4 examples
// =========================================================================

// Example 1 (heap): items come back smallest first, duplicates included.
TEST(heap_pops_in_order) {
    MinHeap<int> h;
    for (int x : {5, 1, 4, 1, 3}) h.push(x);
    CHECK_EQ(h.size(), std::size_t{5});
    CHECK_EQ(h.top(), 1);
    std::vector<int> got;
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, (std::vector<int>{1, 1, 3, 4, 5}));
}

// Example 2 (lru): the least recently USED entry is evicted, and get()
// counts as a use.
TEST(lru_evicts_least_recently_used) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    REQUIRE(c.get("a") != nullptr);   // "a" is now the most recent
    c.put("c", 3);                    // full: "b" must go
    CHECK(c.contains("a"));
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// Example 3 (bst): removing a node with two children keeps the tree sorted,
// keeps every other record, and lowers size() by exactly one.
TEST(bst_remove_two_children) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    REQUIRE(t.remove(70));
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 50, 60, 80}));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("m80"));
    CHECK_EQ(t.size(), std::size_t{4});
}

// Example 4 (ctx): the worked example in spec §4.4.
TEST(ctx_spec_example) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     // 0  protected
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},       // 3  dropped 1st
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  dropped 2nd
        {Role::User, 10, false},       // 6  recent: protected
        {Role::Assistant, 10, false}}; // 7  recent: protected
    ContextPlan p = select_context(items, 50, 2);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4, 6, 7}));
    CHECK_EQ(p.total_tokens, std::size_t{50});
    CHECK(!p.over_budget);
}

// =========================================================================
// Policy — 2 examples
// =========================================================================

// Example 5 (pol): the sliding window. A request exactly `window` seconds
// after an allowed one no longer counts it.
TEST(pol_rate_limit_window_boundary) {
    ManualClock clock(100);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 100
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 101
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 102: two in the window
    clock.advance(8);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 110: 100 has left (110 - 100 = 10)
    CHECK(p.tracked() <= 2u);
}

// Example 6 (pol): first Deny wins and later policies are not asked; with no
// Deny, the FIRST Ask is returned unchanged.
TEST(pol_chain_first_deny_stops_first_ask_wins) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain.add(std::move(deny)));
    REQUIRE(chain.add(std::move(after)));
    d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny
}

// =========================================================================
// Skills — 2 examples
// =========================================================================

// Example 7 (graph): post-order load order, and a cycle message that lists
// only the nodes still on the DFS path (b is already finished).
TEST(graph_order_and_cycle_message) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("a", "b");   // a requires b
    g.add_edge("a", "c");
    g.add_edge("b", "d");
    g.add_edge("c", "d");   // diamond: d is reached twice, but it is not a cycle
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"}));

    g.add_edge("c", "a");   // now a -> c -> a is a cycle
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> c -> a"));
}

// Example 8 (index): rank by number of distinct query words; ties go to the
// smaller doc id.
TEST(index_ranking_and_ties) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("csv table numbers", 10), (std::vector<std::size_t>{1, 0, 2}));
    CHECK_EQ(ix.search("format table", 1), (std::vector<std::size_t>{2}));
    REQUIRE(ix.postings("numbers") != nullptr);
    CHECK_EQ(*ix.postings("numbers"), (std::vector<std::size_t>{0, 1}));
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================

// ----- heap (spec §8 item 1) -----

// top() and pop() on an empty heap throw, including after it was emptied
TEST(heap_empty_throws) {
    MinHeap<int> h;
    CHECK_THROWS(h.top(), std::out_of_range);
    CHECK_THROWS(h.pop(), std::out_of_range);
    h.push(7);
    CHECK_EQ(h.pop(), 7);
    CHECK(h.empty());
    CHECK_THROWS(h.top(), std::out_of_range);
    CHECK_THROWS(h.pop(), std::out_of_range);
}

// k = 0 gives nothing, k > n gives every item largest first (duplicates kept)
TEST(heap_top_k_edge_cases) {
    std::vector<int> v{5, 1, 9, 3, 9, 7};
    CHECK(top_k(v, 0).empty());
    CHECK_EQ(top_k(v, 2), (std::vector<int>{9, 9}));
    CHECK_EQ(top_k(v, 100), (std::vector<int>{9, 9, 7, 5, 3, 1}));
    CHECK(top_k(std::vector<int>{}, 3).empty());
}

// top_k on random data matches the front of a full descending sort
TEST(heap_top_k_matches_full_sort) {
    std::mt19937 rng(42);
    std::vector<int> v;
    for (int i = 0; i < 1000; i++) v.push_back(rng() % 500);   // lots of duplicates
    std::vector<int> sorted = v;
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());   // largest first

    std::size_t ks[] = {1, 10, 100, 1000};
    for (std::size_t k : ks) {
        std::vector<int> want;   // the first k of the full sort
        for (std::size_t i = 0; i < k; i++) want.push_back(sorted[i]);
        CHECK_EQ(top_k(v, k), want);
    }
}

// required printout: top_k with k = 10 vs std::sort on 100,000 random numbers
TEST(heap_timing_top_k_vs_sort) {
    std::mt19937 rng(7);
    std::vector<int> v;
    for (int i = 0; i < 100000; i++) v.push_back(rng() % 1000000);

    auto t0 = std::chrono::steady_clock::now();
    std::vector<int> best = top_k(v, 10);
    auto t1 = std::chrono::steady_clock::now();
    std::vector<int> sorted = v;
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    auto t2 = std::chrono::steady_clock::now();

    double heap_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    double sort_ms = std::chrono::duration<double, std::milli>(t2 - t1).count();
    std::printf("    [timing] n=100000: top_k(k=10) %.3f ms, std::sort %.3f ms\n", heap_ms, sort_ms);

    std::vector<int> want;   // both ways should give the same top 10
    for (int i = 0; i < 10; i++) want.push_back(sorted[i]);
    CHECK_EQ(best, want);
}

// ----- lru (spec §8 item 2) -----

// get() moves an entry to the front, and put() on an existing key updates it
// without evicting anything
TEST(lru_get_refreshes_and_put_updates) {
    LruCache<std::string, int> c(3);
    c.put("a", 1);
    c.put("b", 2);
    c.put("c", 3);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "b", "a"}));
    REQUIRE(c.get("a") != nullptr);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"a", "c", "b"}));

    c.put("b", 20);   // update, not insert
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"b", "a", "c"}));
    REQUIRE(c.get("b") != nullptr);
    CHECK_EQ(*c.get("b"), 20);
    CHECK_EQ(c.size(), std::size_t{3});
    CHECK_EQ(c.stats().evictions, std::size_t{0});
}

// capacity 0 never stores anything; capacity 1 keeps only the newest
TEST(lru_capacity_zero_and_one) {
    LruCache<std::string, int> zero(0);
    zero.put("a", 1);
    CHECK_EQ(zero.size(), std::size_t{0});
    CHECK(zero.get("a") == nullptr);
    CHECK(zero.keys_mru_to_lru().empty());

    LruCache<std::string, int> one(1);
    one.put("a", 1);
    one.put("b", 2);
    CHECK(!one.contains("a"));
    REQUIRE(one.get("b") != nullptr);
    CHECK_EQ(*one.get("b"), 2);
    CHECK_EQ(one.stats().evictions, std::size_t{1});
}

// erase the head, a middle node, then the tail, checking the order each time
TEST(lru_erase_head_middle_tail) {
    LruCache<std::string, int> c(5);
    for (const char* k : {"a", "b", "c", "d", "e"}) c.put(k, 0);   // order e d c b a
    CHECK(c.erase("e"));   // head
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"d", "c", "b", "a"}));
    CHECK(c.erase("c"));   // middle
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"d", "b", "a"}));
    CHECK(c.erase("a"));   // tail
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"d", "b"}));
    CHECK(!c.erase("zzz"));   // not there
    CHECK_EQ(c.size(), std::size_t{2});
    CHECK_EQ(c.stats().evictions, std::size_t{0});   // erase is not an eviction

    c.put("x", 1);   // the list still works after all that
    c.put("y", 1);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"y", "x", "d", "b"}));
}

// hit, miss and eviction counts; contains() changes neither stats nor order
TEST(lru_stats_counts) {
    LruCache<int, int> c(2);
    CHECK(c.get(1) == nullptr);   // miss
    c.put(1, 10);
    c.put(2, 20);
    CHECK(c.get(1) != nullptr);   // hit
    CHECK(c.get(1) != nullptr);   // hit
    c.put(3, 30);                 // evicts 2
    CHECK(c.get(2) == nullptr);   // miss
    CHECK(c.contains(3));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{3, 1}));
    CHECK_EQ(c.stats().hits, std::size_t{2});
    CHECK_EQ(c.stats().misses, std::size_t{2});
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// ----- bst (spec §8 item 3) -----

// ids of the tree in in-order (should always come out sorted)
static std::vector<std::uint64_t> in_order_ids(const MemoryIndex& t) {
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    return ids;
}

// leaf and one-child removes (the two-children case is the given example).
// tree: 50 at the root, 30 and 70 under it, 40 is 30's right child,
// 80 is 70's right child
TEST(bst_remove_leaf_and_one_child) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 40, 80}) REQUIRE(t.insert(MemoryRecord{id, "m"}));
    CHECK(t.remove(40));   // leaf
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{30, 50, 70, 80}));
    CHECK(t.remove(70));   // one child (80 moves up)
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{30, 50, 80}));
    CHECK(!t.remove(999));   // not there
    CHECK_EQ(t.size(), std::size_t{3});
}

// removing the root in all three cases: two children, one child, leaf
TEST(bst_remove_root) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 65}) REQUIRE(t.insert(MemoryRecord{id, "m"}));
    CHECK(t.remove(50));   // two children: successor 60 takes over, its child 65 moves up
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{30, 60, 65, 70}));
    CHECK(t.find(50) == nullptr);
    CHECK(t.remove(60));   // root again, still two children
    CHECK(t.remove(30));
    CHECK(t.remove(65));   // root now has one child (70)
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{70}));
    CHECK(t.remove(70));   // root is a leaf
    CHECK_EQ(t.size(), std::size_t{0});
    CHECK_EQ(t.height(), std::size_t{0});
    CHECK(t.insert(MemoryRecord{5, "again"}));   // still usable
    CHECK_EQ(t.size(), std::size_t{1});
}

// a duplicate id is rejected and changes nothing; in-order is sorted
TEST(bst_duplicate_rejected_in_order_sorted) {
    MemoryIndex t;
    for (std::uint64_t id : {8, 3, 10, 1, 6, 14, 4, 7, 13}) REQUIRE(t.insert(MemoryRecord{id, "m"}));
    CHECK(!t.insert(MemoryRecord{6, "duplicate"}));
    REQUIRE(t.find(6) != nullptr);
    CHECK_EQ(t.find(6)->text, std::string("m"));   // old text kept
    CHECK_EQ(t.size(), std::size_t{9});
    CHECK_EQ(in_order_ids(t), (std::vector<std::uint64_t>{1, 3, 4, 6, 7, 8, 10, 13, 14}));
}

// height() of a hand-drawn shape:
//   level 1:  8
//   level 2:  3, 10
//   level 3:  1, 6 (under 3)   14 (under 10)
//   level 4:  4, 7 (under 6)   13 (under 14)
TEST(bst_height_hand_drawn) {
    MemoryIndex t;
    CHECK_EQ(t.height(), std::size_t{0});   // empty
    t.insert(MemoryRecord{8, "m"});
    CHECK_EQ(t.height(), std::size_t{1});   // one node
    for (std::uint64_t id : {3, 10, 1, 6, 14, 4, 7, 13}) t.insert(MemoryRecord{id, "m"});
    CHECK_EQ(t.height(), std::size_t{4});   // 8 -> 3 -> 6 -> 4 is the longest path
}

// required printout: height after inserting ids 1..1000 in order vs shuffled
TEST(bst_height_sequential_vs_shuffled) {
    std::vector<std::uint64_t> ids;
    for (std::uint64_t i = 1; i <= 1000; i++) ids.push_back(i);

    MemoryIndex in_order;
    for (std::uint64_t id : ids) in_order.insert(MemoryRecord{id, "m"});

    std::mt19937 rng(3);
    std::shuffle(ids.begin(), ids.end(), rng);
    MemoryIndex shuffled;
    for (std::uint64_t id : ids) shuffled.insert(MemoryRecord{id, "m"});

    std::printf("    [height] n=1000: sequential ids %zu, shuffled ids %zu\n",
                in_order.height(), shuffled.height());

    CHECK_EQ(in_order.height(), std::size_t{1000});   // one long right spine
    CHECK(shuffled.height() < 100);                    // random order stays much shorter
    CHECK_EQ(shuffled.size(), std::size_t{1000});
}

// ----- ctx (spec §8 item 4) -----

// system, pinned and recent items are never dropped, even if that leaves
// the total over budget
TEST(ctx_protected_items_survive) {
    std::vector<ContextItem> items{
        {Role::System, 30, false},      // 0  protected (system)
        {Role::Tool, 30, true},         // 1  protected (pinned)
        {Role::Tool, 30, false},        // 2  droppable
        {Role::User, 30, false}};       // 3  protected (recent)
    ContextPlan p = select_context(items, 10, 1);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 3}));
    CHECK_EQ(p.total_tokens, std::size_t{90});
    CHECK(p.over_budget);   // still too big, but nothing else may go
}

// tool results go first, then assistant, then user; oldest first on ties
TEST(ctx_drops_tools_first_then_oldest) {
    std::vector<ContextItem> items{
        {Role::User, 10, false},        // 0  dropped 5th (user goes last)
        {Role::Assistant, 10, false},   // 1  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},        // 2  dropped 1st (oldest tool)
        {Role::Assistant, 10, false},   // 3  dropped 4th
        {Role::Tool, 10, false},        // 4  dropped 2nd
        {Role::User, 10, false}};       // 5  recent: protected
    CHECK_EQ(select_context(items, 50, 1).keep, (std::vector<std::size_t>{0, 1, 3, 4, 5}));
    CHECK_EQ(select_context(items, 40, 1).keep, (std::vector<std::size_t>{0, 1, 3, 5}));
    CHECK_EQ(select_context(items, 30, 1).keep, (std::vector<std::size_t>{0, 3, 5}));
    CHECK_EQ(select_context(items, 20, 1).keep, (std::vector<std::size_t>{0, 5}));
    ContextPlan p = select_context(items, 10, 1);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{5}));
    CHECK_EQ(p.total_tokens, std::size_t{10});
    CHECK(!p.over_budget);
}

// fits already: nothing dropped, over_budget false; empty input works too
TEST(ctx_fits_keeps_everything) {
    std::vector<ContextItem> items{
        {Role::System, 5, false}, {Role::Tool, 5, false}, {Role::User, 5, false}};
    ContextPlan p = select_context(items, 15, 0);   // exactly at the budget
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 2}));
    CHECK_EQ(p.total_tokens, std::size_t{15});
    CHECK(!p.over_budget);

    ContextPlan empty = select_context({}, 0, 2);
    CHECK(empty.keep.empty());
    CHECK_EQ(empty.total_tokens, std::size_t{0});
    CHECK(!empty.over_budget);
}

// ----- pol (spec §8 item 5) -----

// allowlist: listed program allowed, anything else denied (with a reason)
TEST(pol_allowlist_allow_deny) {
    AllowlistPolicy p({"ls", "git"});
    CommandRequest req;
    req.program = "git";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);
    req.program = "rm";
    Decision d = p.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("allowlist"));
    CHECK(!d.reason.empty());

    AllowlistPolicy none({});   // empty list allows nothing
    req.program = "ls";
    CHECK(none.evaluate(req).kind == Decision::Kind::Deny);
}

// patterns: any pattern found in the command line denies; empty patterns
// are ignored (every string "contains" the empty string)
TEST(pol_patterns_deny_and_ignore_empty) {
    ArgumentPatternPolicy p({"", "rm -rf", ";"});
    CommandRequest req;
    req.program = "rm";
    req.args = {"-rf", "/tmp/x"};
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);   // "rm -rf /tmp/x"
    req.program = "ls";
    req.args = {"-l"};
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);  // only "" would match
    req.args = {"a;b"};
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);   // ";" inside an argument
}

// confirm: listed program asks, anything else allowed
TEST(pol_confirm_ask_and_allow) {
    ConfirmPolicy p({"git"});
    CommandRequest req;
    req.program = "git";
    Decision d = p.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("confirm"));
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);
}

// rate limit: denied requests are not recorded, the window refills over
// time, and max 0 denies everything
TEST(pol_rate_limit_refills_and_zero) {
    ManualClock clock(0);
    RateLimitPolicy p(1, 5.0, clock);   // at most 1 per 5 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 0
    clock.advance(4);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 4: still inside
    CHECK_EQ(p.tracked(), std::size_t{1});                  // the deny was not recorded
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 5: 0 has left
    clock.advance(100);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // long gap
    CHECK_EQ(p.tracked(), std::size_t{1});

    RateLimitPolicy zero(0, 5.0, clock);
    CHECK(zero.evaluate(req).kind == Decision::Kind::Deny);
    CHECK_EQ(zero.tracked(), std::size_t{0});
}

// chain: empty chain denies, null child rejected, all-allow gives Allow,
// and a Deny first means nothing after it runs
TEST(pol_chain_empty_null_and_short_circuit) {
    PolicyChain empty;
    CommandRequest req;
    req.program = "ls";
    Decision d = empty.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("chain"));
    CHECK(!empty.add(nullptr));
    CHECK_EQ(empty.size(), std::size_t{0});

    PolicyChain all_ok;
    all_ok.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "a"));
    all_ok.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "b"));
    CHECK(all_ok.evaluate(req).kind == Decision::Kind::Allow);

    auto ask = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask");
    FixedPolicy* ask_ptr = ask.get();
    PolicyChain deny_first;
    deny_first.add(std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no"));
    deny_first.add(std::move(ask));
    CHECK_EQ(deny_first.evaluate(req).policy, std::string("no"));
    CHECK_EQ(ask_ptr->calls, 0);   // Deny beats a later Ask, which never runs
}

// a chain inside a chain: the inner Deny comes back unchanged, still naming
// the policy that made it
TEST(pol_nested_chain) {
    auto inner = std::make_unique<PolicyChain>();
    inner->add(std::make_unique<AllowlistPolicy>(std::vector<std::string>{"ls"}));
    PolicyChain outer;
    outer.add(std::make_unique<ConfirmPolicy>(std::vector<std::string>{"git"}));
    outer.add(std::move(inner));

    CommandRequest req;
    req.program = "rm";
    Decision d = outer.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("allowlist"));   // not "chain"
    req.program = "ls";
    CHECK(outer.evaluate(req).kind == Decision::Kind::Allow);
}

// ----- graph (spec §8 item 6) -----

// a straight chain a -> b -> c loads c, b, a; starting partway works too
TEST(graph_chain_order) {
    DepGraph g;
    for (const char* n : {"a", "b", "c"}) g.add_node(n);
    g.add_edge("a", "b");
    g.add_edge("b", "c");
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"c", "b", "a"}));
    REQUIRE(g.order_from("b", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"c", "b"}));
    CHECK(!g.add_node("a"));       // duplicate node
    CHECK(!g.add_edge("a", "b"));  // duplicate edge
    CHECK(!g.add_edge("zz", "a")); // from must be a node
}

// a diamond loads every skill exactly once
TEST(graph_diamond_each_once) {
    DepGraph g;
    for (const char* n : {"top", "left", "right", "base"}) g.add_node(n);
    g.add_edge("top", "left");
    g.add_edge("top", "right");
    g.add_edge("left", "base");
    g.add_edge("right", "base");
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("top", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"base", "left", "right", "top"}));
    CHECK_EQ(order.size(), std::size_t{4});   // base only once
}

// a self-loop and a three-node cycle give the exact messages; an unknown
// root is reported too
TEST(graph_cycle_messages) {
    DepGraph g;
    for (const char* n : {"self", "a", "b", "c"}) g.add_node(n);
    g.add_edge("self", "self");
    g.add_edge("a", "b");
    g.add_edge("b", "c");
    g.add_edge("c", "a");
    std::vector<std::string> order;
    std::string error;
    CHECK(!g.order_from("self", &order, &error));
    CHECK_EQ(error, std::string("cycle: self -> self"));
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> b -> c -> a"));
    CHECK(!g.order_from("b", &order, &error));
    CHECK_EQ(error, std::string("cycle: b -> c -> a -> b"));   // starts at the root
    CHECK(!g.order_from("nope", &order, &error));
    CHECK_EQ(error, std::string("unknown: nope"));
}

// a requirement that was never added gives the exact missing message
TEST(graph_missing_requirement) {
    DepGraph g;
    g.add_node("release-notes");
    g.add_edge("release-notes", "changelog-format");   // never added as a node
    std::vector<std::string> order;
    std::string error;
    CHECK(!g.order_from("release-notes", &order, &error));
    CHECK_EQ(error, std::string("missing: changelog-format (required by release-notes)"));
}

// dependents: nearest first, alphabetical on ties, never the name itself
TEST(graph_dependents_order) {
    DepGraph g;
    for (const char* n : {"base", "zeta", "alpha", "top"}) g.add_node(n);
    g.add_edge("zeta", "base");    // distance 1
    g.add_edge("alpha", "base");   // distance 1
    g.add_edge("top", "zeta");     // distance 2
    CHECK_EQ(g.dependents("base"), (std::vector<std::string>{"alpha", "zeta", "top"}));
    CHECK(g.dependents("top").empty());
    CHECK(g.dependents("not-a-node").empty());

    g.add_edge("base", "top");     // now a cycle back to base
    CHECK_EQ(g.dependents("base"), (std::vector<std::string>{"alpha", "zeta", "top"}));
}

// ----- index (spec §8 item 7) -----

// a word repeated in one document posts that document only once; words are
// lowercased and split on punctuation (tokenize rules)
TEST(index_postings_once_per_doc) {
    SkillIndex ix;
    ix.add(0, "csv csv CSV report");
    ix.add(1, "read the CSV-file");
    ix.add(2, "git summary");
    REQUIRE(ix.postings("csv") != nullptr);
    CHECK_EQ(*ix.postings("csv"), (std::vector<std::size_t>{0, 1}));   // 0 only once
    REQUIRE(ix.postings("file") != nullptr);
    CHECK_EQ(*ix.postings("file"), (std::vector<std::size_t>{1}));
    CHECK(ix.postings("nothing") == nullptr);
    CHECK_EQ(ix.word_count(), std::size_t{7});   // csv report read the file git summary
}

// ranking edge cases: empty query, unknown words, k = 0, a repeated query
// word only counts once, and equal scores go to the smaller id
TEST(index_ranking_edge_cases) {
    SkillIndex ix;
    ix.add(0, "alpha beta");
    ix.add(1, "beta gamma");
    ix.add(2, "alpha beta gamma");
    ix.add(3, "delta");
    CHECK(ix.search("", 5).empty());
    CHECK(ix.search("zzz", 5).empty());
    CHECK(ix.search("beta", 0).empty());
    CHECK_EQ(ix.search("beta", 10), (std::vector<std::size_t>{0, 1, 2}));        // all tie: by id
    CHECK_EQ(ix.search("beta beta beta", 2), (std::vector<std::size_t>{0, 1}));  // still score 1 each
    CHECK_EQ(ix.search("alpha gamma", 10), (std::vector<std::size_t>{2, 0, 1})); // 2 has both words
}

// required printout: average time per query for search vs linear_search on
// 100, 1,000 and 5,000 generated documents. Both must give the same answers.
TEST(index_timing_vs_linear) {
    int sizes[] = {100, 1000, 5000};
    for (int n : sizes) {
        std::mt19937 rng(1);

        // n documents of 12 random words from a 2,000 word vocabulary
        std::vector<std::string> docs;
        SkillIndex ix;
        for (int i = 0; i < n; i++) {
            std::string doc;
            for (int w = 0; w < 12; w++) doc += "w" + std::to_string(rng() % 2000) + " ";
            docs.push_back(doc);
            ix.add(i, doc);
        }

        // 50 three-word queries (the linear scan is slow, so not too many)
        std::vector<std::string> queries;
        for (int q = 0; q < 50; q++) {
            std::string query;
            for (int w = 0; w < 3; w++) query += "w" + std::to_string(rng() % 2000) + " ";
            queries.push_back(query);
        }

        std::vector<std::vector<std::size_t>> fast, slow;
        auto t0 = std::chrono::steady_clock::now();
        for (const std::string& q : queries) fast.push_back(ix.search(q, 5));
        auto t1 = std::chrono::steady_clock::now();
        for (const std::string& q : queries) slow.push_back(linear_search(docs, q, 5));
        auto t2 = std::chrono::steady_clock::now();

        double index_ms = std::chrono::duration<double, std::milli>(t1 - t0).count() / 50;
        double linear_ms = std::chrono::duration<double, std::milli>(t2 - t1).count() / 50;
        std::printf("    [timing] docs=%d: index %.4f ms/query, linear %.4f ms/query\n",
                    n, index_ms, linear_ms);

        CHECK(fast == slow);   // same rankings both ways
    }
}

int main(int argc, char** argv) { return mt::run_all(argc, argv); }
