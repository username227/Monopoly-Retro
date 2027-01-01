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
        forward("Advance to go. Collect $200.", 0);
        forward("Advance to Illinois Avenue.", 24);
        forward("Advance to St. Charles Place. If you pass go, Collect $200", 11);
        add("Advance token to the nearest Railroad and pay owner Twice the rent to which he is otherwise entitled. If Railroad is unowned, you may buy it from the Bank", A::next_railroad, 2);
        add("Advance token to the nearest Railroad and pay owner Twice the rent to which he is otherwise entitled. If Railroad is unowned, you may buy it from the Bank", A::next_railroad, 2);
        add("Advance token to nearest utility. If unowned you may buy it from the bank. If owned, throw dice and pay owner ten times the amount thrown", A::next_utility, 10);
        add("Bank pays you dividend of $50.", A::collect_bank, 50);
        add("Get out of jail free. This card may be kept until needed or sold", A::release_card);
        add("Go back three spaces.", A::backward, 3);
        add("Go to jail. Go directly to jail. Do not pass go. Do not collect $200.", A::jail);
		add("Make general repairs on all your property. For each house pay $25. For each hotel $100.", A::repairs, 25, 100);
		add(historical ? "Pay poor tax of $15." : "Speeding Fine $15.", A::pay_bank, 15);
        forward("Take a ride on the Reading. Collect $200 as you pass Go.", 5);
        forward("Take a walk on the boardwalk. Advance token to Boardwalk.", 39);
        add(latest ? "You have been elected chairperson of the board. Pay each player $50." :
                     "You have been elected chairman of the board. Pay each player $50.", A::pay_each, 50);
        add("Your building and loan matures. collect $150.", A::collect_bank, 150);
    } else if (kind == DeckKind::community_chest) {
        forward("Advance to go. Collect $200", 0);
        add("Bank error in your favor. Collect $200.", A::collect_bank, 200);
        add(latest ? "You adopt a puppy. Pay $50." : "Doctor's fee. Pay $50.", A::pay_bank, 50);
        add(historical ? "From sale of stock you get $45." : "From sale of stock you get $50.",
            A::collect_bank, historical ? 45 : 50);
        add("Get out of jail free.  This card may be kept until needed or sold.", A::release_card);
        add("Go to jail. Go directly to jail. Do not pass go. do not collect $200.", A::jail);
        add(historical ? "Grand Opera Opening. Collect $50 from every player for opening night seats" :
                         "It is your birthday. Collect $10 from every player", A::collect_each, historical ? 50 : 10);
        add("Income Tax Refund. Collect $20.", A::collect_bank, 20);
        add("Life Insurance Matures. Collect $100.", A::collect_bank, 100);
        add("Pay Hospital $100.", A::pay_bank, 100);
        add(historical ? "Pay School Tax of $150" : "Pay School Fees of $50.", A::pay_bank, historical ? 150 : 50);
        add(historical ? "Receive for Services $25." : "Receive $25 consultancy fee",
            A::collect_bank, 25);
        add(historical ? "Xmas Fund Matures. Collect $100." : "Holiday fund matures. Receive $100.",
            A::collect_bank, 100);
        add("You are assessed for Street Repairs. $40 per house, $115 per hotel.", A::repairs, 40, 115);
        add("You have won second prize in a beauty contest. Collect $10.", A::collect_bank, 10);
        add(latest ? "You received a mysterious inheritance. Collect $100." : "You inherit $100.",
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
            if(board.profile_id()=="uk-classic") {
                if(card.target) {
                    const auto& destination=board.at_position(static_cast<std::size_t>(*card.target));
                    card.description="Advance to "+destination.name+". Collect GO salary if applicable.";
                } else {
                    const auto replace=[&](std::string_view from,std::string_view to) {
                        std::size_t pos=0;
                        while((pos=card.description.find(from,pos))!=std::string::npos) {
                            card.description.replace(pos,from.size(),to);pos+=to.size();
                        }
                    };
                    replace("$","GBP ");replace("Railroad","Station");replace("railroad","station");
                }
            }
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
