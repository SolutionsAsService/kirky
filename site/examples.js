export default [
 {
  "id": "ffi_and_strings",
  "title": "talking to libc",
  "src": "yo chat\nngl talking to libc, yap strings are {ptr, len}, later runs on the way out\n\nfanum tax puts(s: *npc) -> rizz\nfanum tax printf(fmt: *npc, ...) -> rizz\nfanum tax strlen(s: *npc) -> skibidi\n\ncook count_vowels(s: yap) -> rizz\n  highkey n = 0\n  mog i in 0..s.len\n    lowkey c = s[i]\n    sus c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'\n      n += 1\n    ong\n  ong\n  yeet n\nong\n\ncook main() -> rizz\n  later puts(\"bye chat\".ptr)\n  lowkey msg = \"skibidi toilet rizz\"\n  printf(\"%s has %d chars\\n\".ptr, msg.ptr, strlen(msg.ptr) glowup rizz)\n  yap(\"vowels:\", count_vowels(msg), \"len:\", msg.len)\n  sus msg.len > 100\n    ohio(\"this should never run\")\n  ong\n  yeet 0\nong\n\ntouch grass\n"
 },
 {
  "id": "fizzbuzz",
  "title": "fizzbuzz",
  "src": "yo chat\nngl classic. no cap this is the interview question\n\ncook main()\n  mog i in 1..=20\n    sus i % 15 == 0\n      yap(\"fizzbuzz\")\n    nah sus i % 3 == 0\n      yap(\"fizz\")\n    nah sus i % 5 == 0\n      yap(\"buzz\")\n    nah\n      yap(i)\n    ong\n  ong\nong\n\ntouch grass\n"
 },
 {
  "id": "hello",
  "title": "hello",
  "src": "yo chat\nngl the smallest kirky program\n\ncook main()\n  yap(\"hello chat, we are so back\")\nong\n\ntouch grass\n"
 },
 {
  "id": "linked_list",
  "title": "linked list",
  "src": "yo chat\nngl a linked list with manual memory. rent = calloc, evict = free, later = defer\n\ndrip Node\n  val: rizz\n  next: *Node\nong\n\ncook push(head: *Node, v: rizz) -> *Node\n  lowkey n = rent(Node, 1)\n  n.val = v\n  n.next = head\n  yeet n\nong\n\ncook sum(head: *Node) -> rizz\n  highkey total = 0\n  highkey cur = head\n  grind cur != nada\n    total += cur.val\n    cur = cur.next\n  ong\n  yeet total\nong\n\ncook free_all(head: *Node)\n  highkey cur = head\n  grind cur != nada\n    lowkey nxt = cur.next\n    evict(cur)\n    cur = nxt\n  ong\nong\n\ncook main() -> rizz\n  highkey list: *Node = nada\n  mog i in 1..=10\n    list = push(list, i * i)\n  ong\n  later free_all(list)\n  yap(\"sum of squares 1..10 =\", sum(list))\n  sus sum(list) == 385\n    yap(\"W, math is mathing\")\n    yeet 0\n  ong\n  yeet 1\nong\n\ntouch grass\n"
 },
 {
  "id": "sigma_math",
  "title": "sigma math",
  "src": "yo chat\nngl structs, floats, casts, arrays, bit tricks, constants\n\nbussin SKIBIDI_LIMIT: gyatt = 50\nbussin RIZZ_FACTOR: aura = 1.5\n\ndrip Vec2\n  x: aura\n  y: aura\nong\n\ncook len2(v: Vec2) -> aura\n  yeet v.x * v.x + v.y * v.y\nong\n\ncook fib(n: gyatt) -> gyatt\n  sus n < 2\n    yeet n\n  ong\n  yeet fib(n - 1) + fib(n - 2)\nong\n\ncook isqrt(n: gyatt) -> gyatt\n  highkey lo: gyatt = 0\n  highkey hi = n\n  grind lo < hi\n    lowkey m = (lo + hi + 1) / 2\n    sus m * m <= n\n      lo = m\n    nah\n      hi = m - 1\n    ong\n  ong\n  yeet lo\nong\n\ncook main()\n  lowkey v = Vec2{ x: 3.0, y: 4.0 }\n  yap(\"len2 =\", len2(v), \"scaled =\", len2(v) * RIZZ_FACTOR)\n  yap(\"fib(30) =\", fib(30))\n  yap(\"isqrt(1000000007) =\", isqrt(1000000007))\n  yap(\"limit\", SKIBIDI_LIMIT, \"aura\", v.x glowup rizz)\n\n  ngl sieve on rented memory\n  lowkey sieve = rent(vibe, SKIBIDI_LIMIT + 1)\n  highkey count = 0\n  mog i in 2..=SKIBIDI_LIMIT\n    sus !sieve[i]\n      count += 1\n      highkey j = i * i\n      grind j <= SKIBIDI_LIMIT\n        sieve[j] = nocap\n        j += i\n      ong\n    ong\n  ong\n  evict(sieve)\n  yap(\"primes <= 50:\", count)\n\n  lowkey big: sigma = 4000000000\n  yap(\"unsigned\", big, \"shifted\", big >> 4, \"xor\", 0xFF ^ 0x0F)\n  yap(chonk(Vec2), chonk(rizz), chonk(gyatt))\n  mutter(\"no newline then \")\n  spit('!')\n  spit('\\n')\nong\n\ntouch grass\n"
 }
];
