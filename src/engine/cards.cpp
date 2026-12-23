#include "property_game/cards.hpp"

#include <algorithm>
#include <stdexcept>
#include <unordered_set>

namespace property_game {

std::vector<CardDefinition> make_us_cards(DeckKind kind, CardEdition edition) {
    if (edition != CardEdition::original && edition != CardEdition::revision_2008 &&
        edition != CardEdition::latest) throw std::invalid_argument("Unknown built-in card edition");
    const bool historical = edition == CardEdition::original;
    const bool latest = edition == CardEdition::latest;
    using A = CardAction;
    std::vector<CardDefinition> cards;
    const auto add = [&](std::string description, A action, Money amount = 0,
                         Money hotel = 0, std::optional<SpaceId> target = std::nullopt) {
        cards.push_back({static_cast<std::uint64_t>(cards.size()) + 1, std::move(description),
                         action, amount, hotel, target});
    };
    const auto forward = [&](std::string description, unsigned position) {
        add(std::move(description), A::forward, 0, 0, static_cast<SpaceId>(position));
    };
    // Targets are US template positions, mapped to actual stable IDs by make_deck.
    // Text is independently authored.
    if (kind == DeckKind::chance) {
        forward("Head to the starting square.", 0);
        forward("Travel onward to Illinois Avenue.", 24);
        forward("Continue around the board to St. Charles Place.", 11);
        add("Visit the next railway; rent is doubled.", A::next_railroad, 2);
        add("Catch a train at the next railway; rent is doubled.", A::next_railroad, 2);
        add("Visit the next utility; if rent is due, roll again and multiply by ten.", A::next_utility, 10);
        add("Dividend income: receive 50.", A::collect_bank, 50);
        add("Keep this pass for release from jail.", A::release_card);
        add("Reverse your journey by three squares.", A::backward, 3);
        add("Report directly to jail.", A::jail);
        add("Building maintenance: 25 for each house and 100 for each hotel.", A::repairs, 25, 100);
        add(historical ? "Poor tax: owe 15." : "Traffic violation: owe 15.", A::pay_bank, 15);
        forward("Travel to Reading Railroad.", 5);
        forward("Your destination is Boardwalk.", 39);
        add(latest ? "Board chairperson's expenses: pay every opponent 50." :
                     "Board chairman's expenses: pay every opponent 50.", A::pay_each, 50);
        add("Savings and loan proceeds: receive 150.", A::collect_bank, 150);
    } else if (kind == DeckKind::community_chest) {
        forward("Return forward to the starting square.", 0);
        add("A banking correction credits you 200.", A::collect_bank, 200);
        add(latest ? "Puppy adoption expenses: owe 50." : "Medical appointment: owe 50.", A::pay_bank, 50);
        add(historical ? "Share sale proceeds: receive 45." : "Share sale proceeds: receive 50.",
            A::collect_bank, historical ? 45 : 50);
        add("Save this pass to leave jail without a fine.", A::release_card);
        add("Proceed straight to jail.", A::jail);
        add(historical ? "Opera tickets: collect 50 from each opponent." :
                         "Birthday gifts: collect 10 from each opponent.", A::collect_each, historical ? 50 : 10);
        add("Tax reimbursement: receive 20.", A::collect_bank, 20);
        add("Insurance payout: receive 100.", A::collect_bank, 100);
        add("Hospital bill: owe 100.", A::pay_bank, 100);
        add(historical ? "School tax: owe 150." : "Education fees: owe 50.", A::pay_bank, historical ? 150 : 50);
        add(historical ? "Payment for work completed: receive 25." : "Consulting income: receive 25.",
            A::collect_bank, 25);
        add(historical ? "Christmas savings payout: receive 100." : "Holiday savings payout: receive 100.",
            A::collect_bank, 100);
        add("Road maintenance assessment: 40 per house and 115 per hotel.", A::repairs, 40, 115);
        add("Runner-up competition prize: receive 10.", A::collect_bank, 10);
        add(latest ? "An unexpected inheritance brings you 100." : "Estate proceeds: receive 100.",
            A::collect_bank, 100);
    } else throw std::invalid_argument("Unknown deck kind");
    return cards;
}

void shuffle_deck(DeckState& deck) {
    for (auto n = deck.order.size(); n > 1; --n) {
        const auto i = static_cast<std::size_t>(deck.random.uniform_below(n));
        std::swap(deck.order[n - 1], deck.order[i]);
    }
}

DeckState make_deck(const BoardDefinition& board, DeckKind kind, const DeckSetup& setup, std::uint64_t seed) {
    if ((kind != DeckKind::chance && kind != DeckKind::community_chest) ||
        (setup.shuffle != ShuffleMode::cycle && setup.shuffle != ShuffleMode::reshuffle_after_draw))
        throw std::invalid_argument("Invalid deck setting");
    if (setup.edition != CardEdition::custom && !setup.custom_cards.empty())
        throw std::invalid_argument("Custom cards require the custom edition");
    // Regional built-ins are added with regional boards; arbitrary boards use explicit custom decks.
    auto definitions = setup.edition == CardEdition::custom ? setup.custom_cards :
                       make_us_cards(kind, setup.edition);
    if (setup.edition != CardEdition::custom) {
        for (auto& card : definitions) {
            if (card.target) card.target = board.at_position(static_cast<std::size_t>(*card.target)).id;
        }
    }
    if (definitions.empty() || definitions.size() > 256) throw std::invalid_argument("Deck size must be 1..256");
    DeckState deck{kind, setup.edition, setup.shuffle, std::move(definitions), {}, DiceGenerator(seed)};
    std::unordered_set<std::uint64_t> ids;
    using A = CardAction;
    for (const auto& card : deck.definitions) {
        if (card.id == 0 || !ids.insert(card.id).second || card.description.empty() ||
            card.description.size() > 1024 || card.amount < 0 || card.hotel_amount < 0 ||
            (card.action != A::forward && card.target) || (card.action != A::repairs && card.hotel_amount != 0))
            throw std::invalid_argument("Invalid card fields");
        switch (card.action) {
        case A::forward:
            if (!card.target || card.amount != 0) throw std::invalid_argument("Forward card requires target only");
            (void)board.by_id(*card.target);
            break;
        case A::backward:
            if (card.amount < 1 || card.amount >= static_cast<Money>(board.spaces().size()))
                throw std::invalid_argument("Invalid backward distance");
            break;
        case A::next_railroad: case A::next_utility:
            if (card.amount < 1 || card.amount > 100) throw std::invalid_argument("Invalid rent multiplier");
            break;
        case A::collect_percent_each: case A::collect_percent_cash:
            if (card.amount > 100) throw std::invalid_argument("Invalid percentage");
            break;
        case A::jail: case A::release_card:
            if (card.amount != 0) throw std::invalid_argument("Unexpected card amount");
            break;
        case A::collect_bank: case A::pay_bank: case A::collect_each: case A::pay_each:
        case A::repairs: case A::pay_or_chance:
            break;
        default: throw std::invalid_argument("Unsupported card action");
        }
        deck.order.push_back(card.id);
    }
    shuffle_deck(deck);
    return deck;
}

} // namespace property_game
