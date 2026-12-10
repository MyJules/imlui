// Imports both modules: each defines its own file-local `cache`, distinct objects.
import cache_a;
import cache_b;
int main() { return count_a() + count_b() == 2 ? 0 : 1; }
