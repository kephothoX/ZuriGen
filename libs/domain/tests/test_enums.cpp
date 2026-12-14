// Reason codes: names, and the site-wide STOP code appended after the others so
// every older value keeps its number.
#include <gtest/gtest.h>

#include "zg/domain/enums.hpp"

#include <string>

using zg::domain::ReasonCode;

TEST(ReasonCodes, SiteStopActiveHasItsName) {
    EXPECT_EQ(std::string(zg::domain::to_string(ReasonCode::SITE_STOP_ACTIVE)), "SITE_STOP_ACTIVE");
}

TEST(ReasonCodes, SiteStopActiveIsAppendedAfterDetectionUnlocalized) {
    EXPECT_EQ(static_cast<int>(ReasonCode::SITE_STOP_ACTIVE),
              static_cast<int>(ReasonCode::DETECTION_UNLOCALIZED) + 1);
    EXPECT_EQ(static_cast<int>(ReasonCode::INVALID_REQUEST), 0) << "older values are unchanged";
}
