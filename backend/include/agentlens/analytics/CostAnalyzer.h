#pragma once
#include <string>
#include <nlohmann/json.hpp>
#include "agentlens/analytics/TokenAnalyzer.h"

namespace agentlens {

using Json = nlohmann::json;

struct CostBreakdown {
    double inputCost = 0;
    double outputCost = 0;
    double cacheCost = 0;
    double reasoningCost = 0;
    double totalCost = 0;
    std::string currency = "USD";
    bool priced = false;   // true if model has prices configured
};

// Computes cost from token usage and model pricing. Pricing is per 1M tokens by
// default; other units supported. Never fabricates cost when price is unknown.
class CostAnalyzer {
public:
    static CostAnalyzer& instance();

    CostBreakdown compute(const TokenEstimate& tokens,
                          double priceInput, double priceOutput,
                          double priceCache, double priceReasoning,
                          const std::string& priceUnit, const std::string& currency) const;

    // Look up pricing for a model_id from the DB and compute.
    CostBreakdown computeForModel(const std::string& modelId, const TokenEstimate& tokens,
                                  const Json& usage = Json()) const;
};

} // namespace agentlens
