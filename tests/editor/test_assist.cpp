#include "AssistMock.h"

#include <doctest/doctest.h>

#include <string>

using namespace ayana::editor;

TEST_CASE("mock Assist: every example has a scripted answer; unknown requests say so") {
    for (const char* example : assist::mock::kExamplePrompts) {
        CAPTURE(example);
        const assist::mock::Reply reply = assist::mock::replyTo(example);
        CHECK(reply.scripted);
        CHECK_FALSE(reply.text.empty());
    }
    const assist::mock::Reply crate = assist::mock::replyTo("create a cube called Crate at (2,0,0)");
    REQUIRE(crate.proposal);
    CHECK(crate.proposal->title == "Create \"Crate\"");
    CHECK(crate.proposal->changes.size() == 3);
    // A question gets advice, not a change to accept.
    CHECK_FALSE(assist::mock::replyTo(assist::mock::kExamplePrompts[2]).proposal);

    const assist::mock::Reply unknown = assist::mock::replyTo("make my game fun");
    CHECK_FALSE(unknown.scripted);
    CHECK_FALSE(unknown.proposal);
    CHECK(unknown.text.find("preview") != std::string::npos);
    CHECK_FALSE(assist::mock::replyTo("").proposal);
}
