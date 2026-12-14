// Operator authorization for clearing the emergency latch.
#include "zg/transport/operator_auth.hpp"

#include <gtest/gtest.h>

using zg::transport::authorize_reset;
using zg::transport::ClientCredentials;
using zg::transport::ResetDecision;

namespace {
constexpr uint32_t kOperatorGid = 3000;

ClientCredentials client(uint32_t euid, uint32_t egid, std::vector<uint32_t> groups = {}) {
    return ClientCredentials{1234, euid, egid, std::move(groups)};
}
}  // namespace

TEST(OperatorAuth, MemberByEffectiveGroupIsAllowed) {
    EXPECT_EQ(authorize_reset(client(100, kOperatorGid), kOperatorGid), ResetDecision::ALLOWED);
}

TEST(OperatorAuth, MemberBySupplementaryGroupIsAllowed) {
    EXPECT_EQ(authorize_reset(client(100, 100, {20, kOperatorGid}), kOperatorGid), ResetDecision::ALLOWED);
}

TEST(OperatorAuth, NonMemberIsRefused) {
    EXPECT_EQ(authorize_reset(client(100, 100, {20, 21}), kOperatorGid), ResetDecision::REFUSED_NOT_OPERATOR);
}

TEST(OperatorAuth, RootIsNotImplicitlyAnOperator) {
    EXPECT_EQ(authorize_reset(client(0, 0), kOperatorGid), ResetDecision::REFUSED_NOT_OPERATOR);
    EXPECT_EQ(authorize_reset(client(0, 0, {kOperatorGid}), kOperatorGid), ResetDecision::ALLOWED)
        << "root may reset only when explicitly placed in the operator group";
}

TEST(OperatorAuth, NoOperatorGroupConfiguredRefusesEveryone) {
    EXPECT_EQ(authorize_reset(client(0, kOperatorGid, {kOperatorGid}), std::nullopt),
              ResetDecision::REFUSED_NOT_CONFIGURED);
}

TEST(OperatorAuth, MissingCredentialsAreRefused) {
    EXPECT_EQ(authorize_reset(std::nullopt, kOperatorGid), ResetDecision::REFUSED_NO_CREDENTIALS);
}
