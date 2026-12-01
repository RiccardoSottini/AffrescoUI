/// @file
/// @brief The values of the expressions table (expressions.cpp), for tests that evaluate them another way.

#pragma once

#include <affresco/core/Json.hpp>

#include <vector>

/// @brief The values of the table, in order, for tests that evaluate them another way (expression_reads.cpp).
/// @return Them.
std::vector<affresco::json> expressionTableValues();
