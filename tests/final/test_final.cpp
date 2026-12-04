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

namespace {

using Clk = std::chrono::steady_clock;

double ms_since(Clk::time_point start) {
    return std::chrono::duration<double, std::milli>(Clk::now() - start).count();
}

std::vector<std::uint64_t> bst_ids(const MemoryIndex& t) {
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    return ids;
}

CommandRequest cmd(const std::string& program, std::vector<std::string> args = {}) {
    CommandRequest r;
    r.program = program;
    r.args = std::move(args);
    return r;
}

}  // namespace

// ---- heap

TEST(heap_empty_top_and_pop_throw) {
    MinHeap<int> h;
    CHECK_THROWS(h.top(), std::out_of_range);
    CHECK_THROWS(h.pop(), std::out_of_range);
}

TEST(heap_top_k_zero_and_k_bigger_than_n) {
    const std::vector<int> v{5, 1, 9, 3, 7};
    CHECK_EQ(top_k(v, 0), (std::vector<int>{}));
    CHECK_EQ(top_k(v, 50), (std::vector<int>{9, 7, 5, 3, 1}));
}

TEST(heap_top_k_matches_sort_and_timing) {
    std::mt19937 rng(42);
    std::vector<int> v(100000);
    for (int& x : v) x = static_cast<int>(rng());

    auto t0 = Clk::now();
    std::vector<int> best = top_k(v, 10);
    const double heap_ms = ms_since(t0);

    std::vector<int> sorted = v;
    t0 = Clk::now();
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    const double sort_ms = ms_since(t0);

    sorted.resize(10);
    CHECK_EQ(best, sorted);
    std::printf("    [timing] n=100000: top_k(k=10) %.3f ms, std::sort %.3f ms\n", heap_ms, sort_ms);
}

// ---- lru

TEST(lru_put_existing_key_updates_without_evicting) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    c.put("a", 100);
    CHECK_EQ(c.size(), std::size_t{2});
    CHECK_EQ(c.stats().evictions, std::size_t{0});
    CHECK_EQ(*c.get("a"), 100);
}

TEST(lru_capacity_zero_and_one) {
    LruCache<int, int> zero(0);
    zero.put(1, 1);
    CHECK_EQ(zero.size(), std::size_t{0});

    LruCache<int, int> one(1);
    one.put(1, 1);
    one.put(2, 2);
    CHECK_EQ(one.keys_mru_to_lru(), (std::vector<int>{2}));
}

TEST(lru_erase_head_middle_tail) {
    LruCache<int, int> c(5);
    for (int k = 1; k <= 5; ++k) c.put(k, k);   // 5 4 3 2 1
    REQUIRE(c.erase(3));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{5, 4, 2, 1}));
    REQUIRE(c.erase(5));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{4, 2, 1}));
    REQUIRE(c.erase(1));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{4, 2}));
}

TEST(lru_hit_miss_eviction_counts) {
    LruCache<int, int> c(1);
    c.put(1, 1);
    c.get(1);      // hit
    c.get(2);      // miss
    c.put(2, 2);   // evicts 1
    CHECK_EQ(c.stats().hits, std::size_t{1});
    CHECK_EQ(c.stats().misses, std::size_t{1});
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// ---- bst

TEST(bst_remove_leaf_and_one_child) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 20}) REQUIRE(t.insert(MemoryRecord{id, ""}));
    REQUIRE(t.remove(30));   // one child (20)
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{20, 50, 70}));
    REQUIRE(t.remove(70));   // leaf
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{20, 50}));
    CHECK_EQ(t.size(), std::size_t{2});
}

TEST(bst_remove_root) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70}) REQUIRE(t.insert(MemoryRecord{id, ""}));
    REQUIRE(t.remove(50));
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{30, 70}));
    REQUIRE(t.remove(30));
    REQUIRE(t.remove(70));
    CHECK_EQ(t.size(), std::size_t{0});
    CHECK_EQ(t.height(), std::size_t{0});
}

TEST(bst_duplicate_rejected_and_in_order_sorted) {
    MemoryIndex t;
    for (std::uint64_t id : {5, 2, 8, 1, 9}) REQUIRE(t.insert(MemoryRecord{id, ""}));
    CHECK(!t.insert(MemoryRecord{5, "again"}));
    CHECK_EQ(t.size(), std::size_t{5});
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{1, 2, 5, 8, 9}));
}

TEST(bst_height_of_hand_drawn_shape) {
    //      4
    //    2   6
    //   1     7
    MemoryIndex t;
    for (std::uint64_t id : {4, 2, 6, 1, 7}) REQUIRE(t.insert(MemoryRecord{id, ""}));
    CHECK_EQ(t.height(), std::size_t{3});
}

TEST(bst_heights_in_order_vs_shuffled) {
    // before AVL this printed 1000 vs 25
    std::vector<std::uint64_t> ids(1000);
    for (std::uint64_t i = 0; i < 1000; ++i) ids[i] = i + 1;
    MemoryIndex seq;
    for (std::uint64_t id : ids) seq.insert(MemoryRecord{id, ""});

    std::mt19937 rng(309);
    std::shuffle(ids.begin(), ids.end(), rng);
    MemoryIndex shuf;
    for (std::uint64_t id : ids) shuf.insert(MemoryRecord{id, ""});

    std::printf("    [height] ids 1..1000 in order: %zu, shuffled: %zu\n", seq.height(), shuf.height());
    CHECK_EQ(bst_ids(seq), bst_ids(shuf));
}

// bonus: AVL keeps the height low even with sequential ids
TEST(bst_avl_height_stays_low) {
    MemoryIndex t;
    for (std::uint64_t id = 1; id <= 10000; ++id) t.insert(MemoryRecord{id, ""});
    std::printf("    [avl] 10000 sequential inserts: height %zu\n", t.height());
    CHECK(t.height() <= 20);
    std::vector<std::uint64_t> ids;
    for (std::uint64_t id = 1; id <= 10000; ++id) ids.push_back(id);
    std::mt19937 rng(99);
    std::shuffle(ids.begin(), ids.end(), rng);
    for (std::size_t i = 0; i < 5000; ++i) t.remove(ids[i]);   // random removes
    CHECK(t.height() <= 20);
}

// ---- ctx

TEST(ctx_protected_items_survive_and_over_budget) {
    std::vector<ContextItem> items{
        {Role::System, 100, false},
        {Role::Tool, 100, true},     // pinned
        {Role::User, 100, false},
        {Role::Assistant, 100, false}};
    ContextPlan p = select_context(items, 10, 1);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 3}));
    CHECK(p.over_budget);
}

// ---- pol

TEST(pol_each_policy_allow_deny_ask) {
    AllowlistPolicy allow({"ls"});
    CHECK(allow.evaluate(cmd("ls")).kind == Decision::Kind::Allow);
    CHECK(allow.evaluate(cmd("rm")).kind == Decision::Kind::Deny);

    ArgumentPatternPolicy patterns({";", "rm -rf"});
    CHECK(patterns.evaluate(cmd("echo", {"hi"})).kind == Decision::Kind::Allow);
    CHECK(patterns.evaluate(cmd("rm", {"-rf", "/"})).kind == Decision::Kind::Deny);

    ConfirmPolicy confirm({"git"});
    CHECK(confirm.evaluate(cmd("git")).kind == Decision::Kind::Ask);
    CHECK(confirm.evaluate(cmd("ls")).kind == Decision::Kind::Allow);
}

TEST(pol_nested_chain_names_leaf_policy) {
    auto inner = std::make_unique<PolicyChain>();
    inner->add(std::make_unique<AllowlistPolicy>(std::vector<std::string>{"ls"}));
    PolicyChain outer;
    outer.add(std::move(inner));
    Decision d = outer.evaluate(cmd("rm"));
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("allowlist"));
}

// ---- graph

TEST(graph_chain_order) {
    DepGraph g;
    for (const char* n : {"a", "b", "c"}) g.add_node(n);
    g.add_edge("a", "b");
    g.add_edge("b", "c");
    std::vector<std::string> out;
    std::string err;
    REQUIRE(g.order_from("a", &out, &err));
    CHECK_EQ(out, (std::vector<std::string>{"c", "b", "a"}));
}

TEST(graph_cycle_and_missing_messages) {
    std::vector<std::string> out;
    std::string err;

    DepGraph self;
    self.add_node("a");
    self.add_edge("a", "a");
    CHECK(!self.order_from("a", &out, &err));
    CHECK_EQ(err, std::string("cycle: a -> a"));

    DepGraph tri;
    for (const char* n : {"a", "b", "c"}) tri.add_node(n);
    tri.add_edge("a", "b");
    tri.add_edge("b", "c");
    tri.add_edge("c", "a");
    CHECK(!tri.order_from("a", &out, &err));
    CHECK_EQ(err, std::string("cycle: a -> b -> c -> a"));

    DepGraph miss;
    miss.add_node("a");
    miss.add_edge("a", "gone");
    CHECK(!miss.order_from("a", &out, &err));
    CHECK_EQ(err, std::string("missing: gone (required by a)"));
}

TEST(graph_dependents_nearest_first) {
    // b and c need a directly, d needs b
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("c", "a");
    g.add_edge("b", "a");
    g.add_edge("d", "b");
    CHECK_EQ(g.dependents("a"), (std::vector<std::string>{"b", "c", "d"}));
}

// ---- index

TEST(index_postings_once_per_document) {
    SkillIndex ix;
    ix.add(0, "table table format");
    ix.add(1, "table");
    REQUIRE(ix.postings("table") != nullptr);
    CHECK_EQ(*ix.postings("table"), (std::vector<std::size_t>{0, 1}));
}

TEST(index_timing_vs_linear) {
    std::mt19937 rng(5);
    std::vector<std::string> vocab;
    for (int i = 0; i < 2000; ++i) vocab.push_back("w" + std::to_string(i));
    auto pick = [&]() -> const std::string& { return vocab[rng() % vocab.size()]; };

    std::printf("    [timing] documents | index ms/query | linear ms/query\n");
    for (std::size_t n : {100u, 1000u, 5000u}) {
        std::vector<std::string> docs;
        SkillIndex ix;
        for (std::size_t id = 0; id < n; ++id) {
            std::string d;
            for (int w = 0; w < 10; ++w) d += pick() + " ";
            docs.push_back(d);
            ix.add(id, d);
        }
        std::vector<std::string> queries;
        for (int q = 0; q < 50; ++q) queries.push_back(pick() + " " + pick());

        auto t0 = Clk::now();
        for (const std::string& q : queries) ix.search(q, 5);
        const double index_ms = ms_since(t0) / static_cast<double>(queries.size());
        t0 = Clk::now();
        for (const std::string& q : queries) linear_search(docs, q, 5);
        const double linear_ms = ms_since(t0) / static_cast<double>(queries.size());

        std::printf("    [timing] %9zu | %14.4f | %15.4f\n", n, index_ms, linear_ms);
    }
}

int main(int argc, char** argv) { return mt::run_all(argc, argv); }
