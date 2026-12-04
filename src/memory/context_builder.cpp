// src/memory/context_builder.cpp — YOU IMPLEMENT. Spec §4.4.

#include "memory/context_builder.h"
#include "util/min_heap.h"

#include <utility>
#include <vector>

ContextPlan select_context(const std::vector<ContextItem>& items,
                           std::size_t budget, std::size_t keep_recent) {
    ContextPlan plan;
    const std::size_t n = items.size();

    std::size_t total = 0;
    for (const ContextItem& it : items) total += it.tokens;

    std::vector<bool> keep(n, true);

    if (total > budget) {
        // keep_recent can be bigger than n, so don't let this wrap around
        const std::size_t first_recent = (keep_recent >= n) ? 0 : n - keep_recent;

        // (rank, index) pairs, so the top is always the cheapest role, then the oldest
        MinHeap<std::pair<int, std::size_t>> heap;
        for (std::size_t i = 0; i < first_recent; ++i) {
            const ContextItem& it = items[i];
            if (it.role == Role::System || it.pinned) continue;
            heap.push({drop_rank(it.role), i});
        }

        while (total > budget && !heap.empty()) {
            const std::size_t i = heap.pop().second;
            keep[i] = false;
            total -= items[i].tokens;
        }
    }

    for (std::size_t i = 0; i < n; ++i) {
        if (keep[i]) plan.keep.push_back(i);
    }
    plan.total_tokens = total;
    plan.over_budget = total > budget;
    return plan;
}
