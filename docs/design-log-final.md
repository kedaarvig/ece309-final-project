# Final Project Design Log
**Author:** Kedaar Vignesh · **P2 code used:** my own · **P3 code used:** my own
**Tools used:** Claude Code helped debug a context test with wrong expected values, a "'Node' was not declared" error after switching to AVL, and a -Wcomment warning from backslashes in comments. Also CMake, g++ and ASan on WSL2.

## 1. LRU cache: why get and put are O(1)
(a) For a get() hit on a middle node X (between P and N), the map finds X, then I unlink it with P->next = N and N->prev = P, and move it to the front with X->prev = nullptr, X->next = head_, head_->prev = X, and head_ = X. That's six pointer writes.

(b) For a put() that has to evict, the victim is tail_. I set tail_ = victim->prev and tail_->next = nullptr, erase victim->key from the map, and only then delete victim (the other way reads freed memory). The new node goes on the front (node->next = head_, head_->prev = node, head_ = node) and into the map.

Neither has a loop, just the same few pointer changes plus a hash lookup whether the cache holds 3 things or 3 million, so both are O(1) (expected, because of the hash map).

## 2. Heap and top_k
In top_k the heap only ever holds k items, the best k so far, with the worst of those on top. Each item just gets compared against top(). If it's better, I pop the top and push the new one, which is O(log k) since the heap never gets bigger than k. Over n items that's O(n log k). Sorting is O(n log n) and orders items that just get thrown away.

On 100,000 random ints with k = 10, top_k took 0.212 ms and std::sort took 10.279 ms, roughly 48 times slower.

## 3. BST height
With the plain BST, ids 1..1000 in order gave a height of 1000, and shuffled gave 25. In order, every new id is bigger than everything already there, so it always goes right and the tree basically becomes a linked list. That makes find() O(n). At 10,000 ids, 10,000 finds took 163 ms on the sequential tree and only 0.94 ms shuffled.

The fix is balancing, so for the bonus I made it an AVL tree. Each node tracks its height, and inserts and removes rotate on the way back up when one side gets too tall. Now 1..1000 gives height 10 in order and 12 shuffled, 10,000 sequential inserts only reach 14, and the same finds take 0.70 ms.

## 4. Three colors in DFS
Gray means the node is still on the current DFS path, and black means it's completely done. An edge to a gray node loops back to something above you, so that's a real cycle. A black node was just already finished, which is fine. Visited/not visited can't tell those apart.

For example, diamond a>b, a>c, b>d, c>d. The DFS finishes d under b, then c points to d too. A two-color version sees d was visited and calls it a cycle even though there isn't one. With three colors d is black, so it's skipped and the order comes out d b c a.

## 5. Inverted index vs. linear scan
Documents were 10 words each from a 2,000-word vocabulary, averaged over 50 two-word queries.

| documents | index (ms/query) | linear (ms/query) |
|---|---|---|
| 100 | 0.0008 | 0.1958 |
| 1,000 | 0.0021 | 3.0686 |
| 5,000 | 0.0073 | 13.9941 |

The linear scan keeps getting slower as the collection grows since it re-tokenizes every document on every query. The index only looks at the query words' posting lists, so it barely changes. The gap goes from about 250x at 100 documents to about 1,900x at 5,000.

## 6. Threat model
The default chain handles the obvious stuff: it blocks chaining and redirection (;, |, &, backticks, $(, > and <), sudo and rm -rf, it denies anything not on the allowlist, asks me before git, make, g++ or python3, and limits the model to 5 commands a minute, logging everything. What it doesn't do is look at what an allowed program does with its arguments. python3 -c "import os; os.remove('x')" doesn't contain any forbidden pattern, so if I type y it can run anything. cat can also read things like ~/.ssh/id_rsa without even asking, and rm -r -f only gets blocked because rm isn't allowlisted, since "rm -rf" is just a substring match. So it's more of a speed bump with me in the loop than an actual sandbox.

## 7. What I would design differently
If I  had to design the LRU cache again I'd use a sentinel node, basically a dummy whose next is the most recent entry and prev is the least recent. Then every real node always has real neighbors, so unlink and push_front wouldn't need any null checks or special cases for head_ and tail_. 
