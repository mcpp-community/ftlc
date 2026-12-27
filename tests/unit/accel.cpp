// The parts of build acceleration on their own.
import std;
import mcpplibs.mtest;
import ftlc.driver;

using namespace mcpplibs::mtest;

namespace {

UTest jobs{"fork_each runs every job and says which passed", [] {
    const auto passed = Ftl::Accel::fork_each(5, 2, [](auto i) { return int(i == 3); });
    expect(fatal(eq(passed.size(), 5uz)));
    for (std::size_t i = 0; i < passed.size(); ++i) expect((passed[i] != 0) == (i != 3)) << i;
}};

UTest sealed{"a sealed cache entry comes back whole, and damage is rejected", [] {
    std::string entry = "MAGIC-1\nbody";
    Ftl::BuildCache::seal(entry);
    std::string_view body;
    expect(fatal(Ftl::BuildCache::unseal(entry, "MAGIC-1\n", body)));
    expect(eq(std::string(body), std::string("body")));
    expect(!Ftl::BuildCache::unseal(entry, "MAGIC-2\n", body)) << "another kind of entry";
    entry[10] ^= 1;
    expect(!Ftl::BuildCache::unseal(entry, "MAGIC-1\n", body)) << "a changed byte";
}};

}
