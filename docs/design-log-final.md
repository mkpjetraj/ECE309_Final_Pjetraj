# Final Project Design Log
**Author:** Kole Pjetraj · **P2 code used:** my own · **P3 code used:** my own
**Tools used:** I used Claude to create a work plan for me to follow (splitting up the project into smaller steps I could tackle piecewise), to comment out parts of the code I wrote to highlight what sections come from what part of the spec  (So I knew I got everything done), and to look over my comments for accuracy, typos, and whatnot. I also got it to explain some fo the concepts like LRU cache and the three-color DFS so I knew everything I needed to know before I started.

**non-AI tools** I am not very savvy with git/github so I did a lot of development in a local folder and moved things to my git as I finished and tested them over time. The final repo builds!!


## 1. LRU cache: why get and put are O(1)

I made the cache as a custom double linked list w/ head being most recent and tail beign least recent, and an unordered map such thaT the node for any key is accessed in O(1) without having to traverse the list. 

a. get() hit on middle node: using node n w/ prev "p" and next "q" the map finds n, then uses unlink(n) to set p->next to q, and q->prev to p. n->prev and n->next are both set to nullptr. push_front(n) sets n->next to head, head->prev to n, and head to n. total 7 pointer edits for this op.

b. put() that evicts: for victim = tail, unlink(victim) makes victim->prev->next set to nullptr and tail set to victim->prev. victims two pointers (double list) are cleared, and the key is erased from map before the victim is deleted (avoid freed memory). The new node is n->next as head, head->prev as n, and head and the key as n. 

neither of these uses a loop, both do a fixed num of pointer edits and use constant O(1) hash ops, so everything is O(1)


## 2. Heap and top_k

top_k keeps min heap of max k items, being the best k items so far with the worst at the top (min heap ofc). Each of the n items costs mac one push and one pop for the heap of size k, which should be O(Logk), THe total then would be O(nLogk) time and O(k) for space. Full sorting is O(nLogn) bc it orders all n items. 

ex from testing:

using n : 100,000, top_k for k=10: 15.871ms, std::sort: 164.109ms
that makes it roughly 10x faster to use top_k 


## 3. BST height

for n = 1000, heights: sequential IDs: 1000, shuffled IDs: 21 

sequential IDs degenerate the tree bc if they are distributed in order: 1, 2, 3, etc, every new ID is larger than everything so far in the BST and therefore always goes to the right, making the tree one long list of height n (nodes). find then would follow a path from the root, making it O(n) instead of O(logn) because its basically just acting as a linked list. 

Shuffled tree came out at height 21, which although being about twice the ideal of 10 for 1000 shuffled IDs, is much better than 1000 with sequential IDs. A way to fix this would be to use a self-balancing tree like the AVL tree. 

## 4. Three colors in DFS

three color structure:

White: not seen
Grey: on current DFS path
Black: done

a cycle happens if an edge goes back to a node that is still on the path (grey). a black node is safe to reach again as it has already been completely explored. 

with only binary visited / not visited, a cycle can be reported when it isnt really there, for example a diamond w/ n1 -> n2, n1 -> n3, n2 -> n4, and n3 -> n4 (sorry for the convolution idk how to make graphics in md), DFS would visit n1, n2, n4, and then go back to n1 and then to n3 and report a cycle when seeing n4 has already been visited, even though there isnt a cycle present. Using the three-color method, this would be avoided as n4 would already be black when n3 was being visited. 

## 5. Inverted index vs. linear scan

Avg time per query w/ my test for index timing (50 3-word queries, 12-word documents)

**note to TA: sorry I am not great at making tables in MD but this should do:** 

| documents | index (ms/query) | linear (ms/query) |
|---|---|---|
| 100 | 0.043 | 7.26 |
| 1,000 | 0.087 | 75.3 |
| 5,000 | 0.302 | 372.2|

linear scan looks over and tokenizes every doc on every query, grows with n (ex 10x docs is 10x time). index only touches posting lists in query, much shorter than full collection so it doesnt grow a whole lot. At 5000 docs the index is ~1000x faster

## 6. Threat model

The default policy chain will block shell threats like pipes, redirects, and chaining, as well as rm -rf, and sudo commands. It only runs programs on the allowed list, and asks before running git, python3, g++, and make, plus limits a runaway model to only 5 commands a minute. However, an allowed program can still do damage, such as python3 (allowed) deleting files without using any of the blocked characters (only the users approval of the ask can block it) Also, make and git can run other code through makefiles and whatnot. 

## 7. What I would design differently

I think if I were to do something differently I would make the memory index an AVL tree. Since IDs arrive in increasing order, the BST is going to hit the worst case scenario, and just function as a linked list. Thanks!