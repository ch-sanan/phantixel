// Huffman codes give common values short codes and rare values long ones. PNG and JPG files both use them.
#ifndef PHANTIXEL_HUFFMAN_H
#define PHANTIXEL_HUFFMAN_H

#include <cstddef>
#include <functional>
#include <queue>
#include <utility>
#include <vector>

// Works out how many bits each value's code should have, from how often each value is used.
// Unused values get 0. No code is longer than `longest`.
inline std::vector<int> codeLengths(std::vector<size_t> uses, int longest) {
    size_t used = 0;
    for (size_t u : uses) used += u > 0;
    for (size_t i = 0; used < 2; i++)       // a code needs at least two values to be complete
        if (!uses[i]) uses[i] = 1, used++;

    while (true) {
        // Join the two rarest groups again and again. Each value ends up one bit longer every time its group is joined.
        typedef std::pair<size_t, int> Group;       // how often it is used, and its number
        std::priority_queue<Group, std::vector<Group>, std::greater<Group>> groups;
        std::vector<int> joinedInto(uses.size(), -1);
        for (size_t i = 0; i < uses.size(); i++)
            if (uses[i]) groups.push(Group(uses[i], (int)i));
        while (groups.size() > 1) {
            Group a = groups.top();
            groups.pop();
            Group b = groups.top();
            groups.pop();
            joinedInto[a.second] = joinedInto[b.second] = (int)joinedInto.size();
            groups.push(Group(a.first + b.first, (int)joinedInto.size()));
            joinedInto.push_back(-1);
        }

        std::vector<int> depth(joinedInto.size(), 0);
        int deepest = 0;
        for (size_t i = joinedInto.size() - 1; i-- > 0;)
            if (joinedInto[i] >= 0) deepest = std::max(deepest, depth[i] = depth[joinedInto[i]] + 1);
        depth.resize(uses.size());
        if (deepest <= longest) return depth;
        for (size_t& u : uses)
            if (u) u = u / 2 + 1;           // makes the uses more alike, which makes the longest code shorter
    }
}

// Both file types number their codes the same way: short codes first, then by value
inline std::vector<unsigned> codesFor(const std::vector<int>& lengths) {
    std::vector<unsigned> codes(lengths.size(), 0);
    unsigned next = 0;
    for (int length = 1; length <= 16; length++, next <<= 1)
        for (size_t i = 0; i < lengths.size(); i++)
            if (lengths[i] == length) codes[i] = next++;
    return codes;
}

#endif
