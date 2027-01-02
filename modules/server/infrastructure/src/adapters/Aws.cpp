/// @file
/// AWS's products, by the protocol each is reached by (Aws.hpp). What Terraform makes of them: AwsConfiguration.hpp.

#include "Aws.hpp"

#include "AwsConfiguration.hpp"

#include <algorithm>
#include <array>

namespace affresco::infrastructure {

namespace {

/// What a queue can be.
constexpr std::array<std::string_view, 1> queueKind = {"queue"};
/// Its options.
constexpr std::array<std::string_view, 1> sqsKeys = {"fifo"};

/// What a queue of SQS promises depends on whether it is a FIFO one.
/// @param promise The promise. @param is Its options. @return Why it can't keep it, or "".
std::string_view sqsBreaks(std::string_view promise, const json& is) {
	const bool fifo = is.value("fifo", false);
	if(promise == "orderBy" && !fifo) return "is a plain queue, which keeps no order: say :fifo true";
	if(promise == "dedupe" && !fifo) return "is a plain queue, which hands over repeats: say :fifo true";
	if(promise == "delay" && fifo) return "keeps an order, so it can't hold one message back";
	return "";
}

/// The products only AWS has.
constexpr std::array own = {
    Product{"sqs", "a queue of SQS", queueKind, sqsKeys, Product::Takes::Nothing, false, sqsBreaks}};

/// AWS's names for what a word means.
struct Named {
	std::string_view word;                      ///< `postgres`.
	std::array<std::string_view, 2> names = {}; ///< Its products that are one; "" for no other.
	std::size_t count = 1;                      ///< How many.
};
/// Its names, by word.
constexpr std::array names = {Named{"postgres", {"aurora", "rds"}, 2},
                              Named{"s3", {"s3"}},
                              Named{"model", {"bedrock"}},
                              Named{"otlp", {"cloudwatch"}},
                              Named{"redis", {"elasticache"}},
                              Named{"kafka", {"msk"}},
                              Named{"amqp", {"amazon-mq"}},
                              Named{"containers", {"fargate"}},
                              Named{"store", {"secrets-manager"}},
                              Named{"http", {"alb"}}};

/// AWS.
class Aws final : public Adapter {
public:
	[[nodiscard]] std::string_view name() const noexcept override { return "aws"; }
	[[nodiscard]] std::span<const Product> products() const noexcept override { return own; }
	[[nodiscard]] std::span<const std::string_view> named(std::string_view word) const noexcept override {
		// NOLINTNEXTLINE(readability-qualified-auto): an iterator, which only some libraries make a pointer
		const auto found = std::ranges::find(names, word, &Named::word);
		if(found == names.end()) return {};
		return std::span(found->names).first(found->count);
	}
	[[nodiscard]] bool isRegion(std::string_view region) const override { // eu-south-1
		const std::size_t dash = region.rfind('-');
		return dash != std::string_view::npos && dash > 2 && dash + 2 == region.size() && region.back() >= '1' &&
		       region.back() <= '9' &&
		       std::ranges::all_of(region.substr(0, dash), [](char c) { return c == '-' || (c >= 'a' && c <= 'z'); });
	}
	[[nodiscard]] std::vector<Thing> things(const Infrastructure& infrastructure,
	                                        const server::Program& program) const override {
		return AwsConfiguration(infrastructure, program).things();
	}
	[[nodiscard]] std::map<std::string, std::string> files(const Infrastructure& infrastructure,
	                                                       const server::Program& program,
	                                                       const std::vector<std::string>& aside) const override {
		return AwsConfiguration(infrastructure, program).files(aside);
	}
	[[nodiscard]] std::string_view applying() const noexcept override {
		return "terraform init && terraform plan (or tofu), with the owner's own credentials and state\n";
	}
};

} // namespace

const Adapter& awsAdapter() noexcept {
	static const Aws aws;
	return aws;
}

} // namespace affresco::infrastructure
