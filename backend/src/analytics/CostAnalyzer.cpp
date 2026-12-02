#include "agentlens/analytics/CostAnalyzer.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/utils/JsonUtil.h"

namespace agentlens {

CostAnalyzer& CostAnalyzer::instance() {
    static CostAnalyzer inst;
    return inst;
}

CostBreakdown CostAnalyzer::compute(const TokenEstimate& tokens,
                                    double priceInput, double priceOutput,
                                    double priceCache, double priceReasoning,
                                    const std::string& priceUnit, const std::string& currency) const {
    CostBreakdown cb;
    cb.currency = currency;
    if (priceInput <= 0 && priceOutput <= 0 && priceCache <= 0 && priceReasoning <= 0) {
        cb.priced = false;
        return cb;
    }
    cb.priced = true;
    double divisor = 1000000.0;
    if (priceUnit == "per_1k_tokens") divisor = 1000.0;
    else if (priceUnit == "per_token") divisor = 1.0;

    cb.inputCost = (tokens.inputTokens / divisor) * priceInput;
    cb.outputCost = (tokens.outputTokens / divisor) * priceOutput;
    // cache/reasoning prices optional
    if (priceCache > 0 && tokens.inputTokens > 0) cb.cacheCost = 0; // cache tokens accounted separately if provided
    if (priceReasoning > 0) cb.reasoningCost = 0;
    cb.totalCost = cb.inputCost + cb.outputCost + cb.cacheCost + cb.reasoningCost;
    return cb;
}

CostBreakdown CostAnalyzer::computeForModel(const std::string& modelId, const TokenEstimate& tokens,
                                            const Json&) const {
    auto row = DatabaseManager::instance().queryOne(
        "SELECT price_input, price_output, price_cache, price_reasoning, price_unit, currency "
        "FROM models WHERE model_id = ? OR id = ? LIMIT 1",
        {modelId, modelId});
    if (row.is_null() || !row.is_object()) return CostBreakdown();
    return compute(tokens, row.value("price_input", 0.0), row.value("price_output", 0.0),
                   row.value("price_cache", 0.0), row.value("price_reasoning", 0.0),
                   row.value("price_unit", "per_1m_tokens"), row.value("currency", "USD"));
}

} // namespace agentlens
