// macOS only (MAC_PORT.md step 3): the MSL of every library shader compiles with Apple's Metal
// compiler, through the same newLibraryWithSource call the Metal backend uses.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "msl_corpus.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace vjjjj;

TEST_CASE("Every library shader's MSL compiles with Metal", "[engine][msl][metal]") {
    auto dxc = engine::Dxc::create();
    INFO((dxc ? std::string() : dxc.error()));
    REQUIRE(dxc.has_value());
    const test::MslCorpus corpus = test::translate_library(*dxc);
    REQUIRE(corpus.failures.empty()); // details in "Every library shader translates..."
    REQUIRE(!corpus.stages.empty());

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    REQUIRE(device != nil);
    UNSCOPED_INFO("Metal device: " << device.name.UTF8String);
    MTLCompileOptions* options = [MTLCompileOptions new];
    options.languageVersion = MTLLanguageVersion3_0;

    std::vector<std::string> failures;
    for (const test::MslStage& s : corpus.stages) {
        @autoreleasepool {
            NSError* error = nil;
            NSString* source = [NSString stringWithUTF8String:s.msl.source.c_str()];
            id<MTLLibrary> library = [device newLibraryWithSource:source options:options error:&error];
            if (!library) {
                failures.push_back(s.file + " " + s.entry + ": " + (error ? error.localizedDescription.UTF8String : "unknown error"));
                continue;
            }
            if (![library newFunctionWithName:[NSString stringWithUTF8String:s.msl.entry.c_str()]]) {
                failures.push_back(s.file + " " + s.entry + ": no function " + s.msl.entry + " in the compiled library");
            }
        }
    }
    for (const auto& f : failures) UNSCOPED_INFO(f);
    INFO(corpus.stages.size() << " stages, " << failures.size() << " failed to compile");
    CHECK(failures.empty());
}
