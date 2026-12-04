// src/skills/skill_index.cpp — YOU IMPLEMENT. Spec §6.3.

#include "skills/skill_index.h"
#include "util/min_heap.h"
#include "util/text.h"

#include <string>
#include <utility>

void SkillIndex::add(std::size_t doc_id, std::string_view text) {
    for (const std::string& word : unique_tokens(text)) postings_[word].push_back(doc_id);
}

const std::vector<std::size_t>* SkillIndex::postings(std::string_view word) const {
    auto it = postings_.find(std::string(word));
    return it == postings_.end() ? nullptr : &it->second;
}

std::size_t SkillIndex::word_count() const noexcept { return postings_.size(); }

std::vector<std::size_t> SkillIndex::search(std::string_view query, std::size_t k) const {
    if (k == 0) return {};

    // only docs on the query words' posting lists ever get scored
    std::unordered_map<std::size_t, std::size_t> score;
    for (const std::string& word : unique_tokens(query)) {
        auto it = postings_.find(word);
        if (it == postings_.end()) continue;
        for (std::size_t doc : it->second) ++score[doc];
    }
    if (score.empty()) return {};

    using Hit = std::pair<std::size_t, std::size_t>;   // (score, doc_id)
    std::vector<Hit> hits;
    hits.reserve(score.size());
    for (const auto& [doc, s] : score) hits.push_back({s, doc});

    // lower score loses; on a tie the bigger id loses
    auto worse = [](const Hit& a, const Hit& b) {
        return a.first != b.first ? a.first < b.first : a.second > b.second;
    };

    std::vector<std::size_t> out;
    for (const Hit& h : top_k(hits, k, worse)) out.push_back(h.second);
    return out;
}
