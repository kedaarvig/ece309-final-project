// src/policy/policy_chain.cpp — YOU IMPLEMENT. Spec §5.3.

#include "policy/policy_chain.h"

#include <utility>

bool PolicyChain::add(std::unique_ptr<Policy> child) {
    if (!child) return false;
    children_.push_back(std::move(child));
    return true;
}

std::size_t PolicyChain::size() const noexcept { return children_.size(); }

Decision PolicyChain::evaluate(const CommandRequest& req) {
    if (children_.empty()) return Decision::deny("empty policy chain denies by default", name());

    bool     have_ask = false;
    Decision first_ask;
    for (const auto& child : children_) {
        Decision d = child->evaluate(req);
        if (d.kind == Decision::Kind::Deny) return d;   // stop right away
        if (d.kind == Decision::Kind::Ask && !have_ask) {
            first_ask = std::move(d);
            have_ask = true;
        }
    }
    if (have_ask) return first_ask;
    return Decision::allow("every policy allowed it", name());
}
