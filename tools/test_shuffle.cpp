// Test of the photo order on a computer: g++ -std=c++17 -o /tmp/t tools/test_shuffle.cpp -I JADE_Touch* && /tmp/t
#include "shuffle.h"
#include <cstdio>
#include <random>
#include <set>
#include <string>
#include <vector>
#define CHECK(c) do { if (!(c)) { printf("FEHLER Zeile %d: %s\n", __LINE__, #c); return 1; } } while (0)
int main() {
  std::mt19937 g(7);
  auto rnd = [&] { return (uint32_t)g(); };
  auto make = [](int n) { std::vector<std::string> v; char b[16]; for (int i = 1; i <= n; i++) { snprintf(b, 16, "%03d.jpg", i); v.push_back(b); } return v; };
  for (int n : {1, 2, 3, 31, 300}) {
    auto v = make(n);
    Shuffle s;
    int last = -1;
    std::set<int> firsts;
    for (int round = 0; round < 40; round++) {
      std::set<int> seen;
      for (int i = 0; i < n; i++) {
        Shuffle boot; boot.seed = s.seed; boot.pos = s.pos; s = boot;  // restart before every photo
        int k = s.next(v, rnd);
        CHECK(k >= 0 && k < n);
        CHECK(seen.insert(k).second);      // no repeat within a round
        CHECK(n == 1 || k != last);        // nor across two rounds
        CHECK(s.next(v, rnd) == k);        // asking again changes nothing
        CHECK(s.shown(v, k));
        if (!i) firsts.insert(k);
        last = k;
      }
      CHECK((int)seen.size() == n);
    }
    if (n >= 31) CHECK(firsts.size() > 10);  // rounds start with different photos
  }
  // delete and add photos in the middle of a round: the shown ones do not come back, the others all come
  auto v = make(30);
  Shuffle s;
  std::set<std::string> seen;
  for (int i = 0; i < 10; i++) { int k = s.next(v, rnd); s.shown(v, k); seen.insert(v[k]); }
  v.erase(v.begin() + 4);
  v.push_back("031.jpg");
  CHECK(!s.shown(v, (s.next(v, rnd) + 1) % (int)v.size()));  // an uploaded photo shown out of turn keeps the position
  for (int k; (k = s.following(v)) >= 0;) { s.shown(v, k); CHECK(seen.insert(v[k]).second); }
  for (int i = 0; i < 29; i++) CHECK(seen.count(v[i]));
  std::vector<std::string> none;
  CHECK(s.next(none, rnd) == -1);
  puts("ok");
}
