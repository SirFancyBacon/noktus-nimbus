#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "script/vm.hpp"

// The Luau VM packs' scripts will run in (script/vm.hpp): chunks compiled and run in sandboxed threads, errors returned as text, the
// libraries read-only, each chunk's globals its own.
namespace dc::test {

TEST(ScriptVm, AChunkRuns) {
    script::Vm vm;
    EXPECT_EQ(vm.Run("ok", "local total = 0 for i = 1, 10 do total += i end assert(total == 55)"), std::nullopt);
}

TEST(ScriptVm, ASyntaxErrorIsReturnedWithItsChunkAndLine) {
    script::Vm                       vm;
    const std::optional<std::string> error = vm.Run("pack/main.luau", "local x = \n\n = 1");
    ASSERT_TRUE(error.has_value());
    EXPECT_TRUE(error->starts_with("pack/main.luau:3:")) << *error;
}

TEST(ScriptVm, AnErrorRaisedAsItRunsIsReturned) {
    script::Vm                       vm;
    const std::optional<std::string> error = vm.Run("pack/main.luau", "local t = nil\nlocal n = t.field");
    ASSERT_TRUE(error.has_value());
    EXPECT_TRUE(error->starts_with("pack/main.luau:2:")) << *error;
    EXPECT_EQ(vm.Run("after", "assert(true)"), std::nullopt) << "the VM still runs chunks after one failed";
}

TEST(ScriptVm, TheLibrariesAreReadOnly) {
    script::Vm vm;
    for (const char *write : {"string.upper = nil", "math.pi = 3", "_G.shared_name = 1"}) {
        const std::optional<std::string> error = vm.Run("write", write);
        ASSERT_TRUE(error.has_value()) << write;
        EXPECT_NE(error->find("readonly"), std::string::npos) << write << ": " << *error;
    }
    EXPECT_EQ(vm.Run("read", "assert(string.upper('a') == 'A')"), std::nullopt);
}

TEST(ScriptVm, AnErrorWithoutAPositionOrText) {
    script::Vm vm;
    EXPECT_EQ(vm.Run("pack/main.luau", "error('plain', 0)"), std::optional<std::string>("plain"));
    EXPECT_EQ(vm.Run("pack/main.luau", "error({})"), std::optional<std::string>("an error with no message"));
}

TEST(ScriptVm, EachChunksGlobalsAreItsOwn) {
    script::Vm vm;
    EXPECT_EQ(vm.Run("one", "shared_name = 1 assert(shared_name == 1)"), std::nullopt);
    EXPECT_EQ(vm.Run("two", "assert(shared_name == nil)"), std::nullopt);
}

TEST(ScriptVm, NoWayToLoadCodeOrReachTheSystem) {
    script::Vm vm;
    EXPECT_EQ(vm.Run("loaders", "assert(load == nil and loadstring == nil and dofile == nil and loadfile == nil and require == nil)"), std::nullopt);
    EXPECT_EQ(vm.Run("system", "assert(io == nil and package == nil and os.execute == nil and os.remove == nil and os.getenv == nil)"),
              std::nullopt);
}

} // namespace dc::test
