#include "property_game/game_state.hpp"

#include <algorithm>
#include <compare>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace property_game {
namespace {

// Integer-valued, bounded heuristic. Extreme custom economies cannot overflow
// the score, even when averaging every card in a 256-card deck.
constexpr Money score_limit = std::numeric_limits<Money>::max() / 4096;
constexpr Money money_max = std::numeric_limits<Money>::max();
Money add_positive(Money a, Money b) { return b > money_max - a ? money_max : a + b; }
Money multiply(Money a, Money b) { return b != 0 && a > money_max / b ? money_max : a * b; }
Money percent(Money amount, Money rate) {
    return add_positive(multiply(amount / 100, rate), (amount % 100) * rate / 100);
}
struct Score {
    int solvency{}; // 0 cash-funded, -1000 debt, -2000 no estimated financing
    Money value{};
    auto operator<=>(const Score&) const = default;
};
struct Projection {
    Money cash{};
    std::optional<Money> bank;
    Score score;
    bool circuit{};
    bool stopped{};
    bool uncertain{};
};
void benefit(Projection& p, Money change) {
    p.score.value = std::clamp(p.score.value + std::clamp(change, -score_limit, score_limit),
                               -score_limit, score_limit);
}
std::string describe(DiceRoll roll, std::optional<SpeedFace> speed) {
    auto s = std::to_string(roll.first) + "+" + std::to_string(roll.second);
    if (speed) s += "/speed=" + std::to_string(static_cast<unsigned>(*speed));
    return s;
}

// Pure public-state projection; never calls a gameplay command, RNG, or reads
// the hidden deck order. Choice-producing faces are valued by their best legal
// option, not by a prediction of the controller's eventual decision.
class Evaluator {
public:
    Evaluator(const GameState& game, PlayerId id)
        : g(game), who(game.player(id)), rules(game.rules()), board(game.board()) {
        Money building_remainder=0;
        for (const auto& s : board.spaces()) {
            if (!s.deed || g.property(s.id).owner != id) continue;
            const auto& deed = g.property(s.id);
            if (!deed.mortgage_principal)
                financing = add_positive(financing, s.deed->mortgage_value);
            for (const auto& unit : deed.development_costs) {
                financing = add_positive(financing, unit.cost / 2);
                building_remainder += unit.cost % 2;
                financing = add_positive(financing, building_remainder / 2);
                building_remainder %= 2;
            }
        }
        // Jail is a cost while deeds remain available; on a developed board,
        // temporary protection from nearby opposing rent can be valuable.
        Money exposure = 0;
        std::uint32_t samples = 0;
        const auto jail = std::find_if(board.spaces().begin(), board.spaces().end(),
            [](const auto& s){ return s.kind == SpaceKind::jail; });
        const auto start = board.position_of(jail->id);
        for (std::uint32_t a=1; a<=rules.dice_sides; ++a)
            for (std::uint32_t b=1; b<=rules.dice_sides; ++b) {
                const auto& s=board.at_position((start+a+b)%board.spaces().size());
                if (s.deed && g.property(s.id).owner && g.property(s.id).owner != who.id)
                    exposure += std::min(score_limit, rent(s.id,a+b));
                ++samples;
            }
        jail_value = exposure/static_cast<Money>(samples) - std::min(score_limit,rules.go_salary/4);
        if (!rules.jailed_receive_rent) jail_value -= std::min(score_limit,rules.go_salary/4);
    }

    Score movement(DiceRoll roll, std::optional<SpeedFace> speed) const {
        auto p = initial();
        const auto from = board.position_of(who.location);
        if (who.jailed) {
            if (!roll.doubles()) {
                if (who.failed_jail_rolls+1U < rules.jail_attempt_limit) {
                    benefit(p,jail_value);
                    return p.score;
                }
                charge(p, rules.jail_fine, true);
            }
            return forward(p,from,roll.total(),roll,0,false,true).score;
        }
        const bool triple = speed && *speed <= SpeedFace::three && roll.doubles() &&
                            roll.first == static_cast<std::uint32_t>(*speed);
        if (!triple && roll.doubles() && g.consecutive_doubles()==2U) {
            benefit(p,jail_value);
            return p.score;
        }
        const auto bonus = speed && *speed <= SpeedFace::three ? static_cast<std::uint32_t>(*speed) : 0U;
        const bool extra = roll.doubles() && !triple;
        const auto evaluate = [&](std::size_t distance) {
            auto result = forward(p,from,distance,roll,bonus,true,true);
            const auto pos=(from+distance)%board.spaces().size();
            if (speed==SpeedFace::express && !result.stopped && !result.uncertain) {
                // The first unowned deed (or payable rival deed) strictly
                // after the initial landing. Optional purchases remain choices.
                std::optional<std::size_t> target;
                for (std::size_t step=1;step<board.spaces().size();++step) {
                    const auto& s=board.at_position((pos+step)%board.spaces().size());
                    if (s.deed && !g.property(s.id).owner) {target=step;break;}
                }
                if (!target)
                    for (std::size_t step=1;step<board.spaces().size();++step) {
                        const auto& s=board.at_position((pos+step)%board.spaces().size());
                        if (s.deed && g.property(s.id).owner && g.property(s.id).owner!=who.id &&
                            rent(s.id,roll.total())>0) {target=step;break;}
                    }
                if (target) result=forward(result,pos,*target,roll,0,false,true);
            }
            if (extra && !result.stopped) benefit(result,rules.go_salary/20);
            return result.score;
        };
        if (triple || speed==SpeedFace::bus) {
            Score best{std::numeric_limits<int>::min(),-score_limit};
            if (triple) {
                for (std::size_t step=0;step<board.spaces().size();++step)
                    best=std::max(best,evaluate(step));
            } else {
                for (const auto step:{roll.first,roll.second,roll.total()})
                    best=std::max(best,evaluate(step));
            }
            return best;
        }
        return evaluate(roll.total()+bonus);
    }

    Score utility(SpaceId space, std::uint32_t multiplier, DiceRoll roll) const {
        auto p=initial();
        charge(p,multiplier ? multiply(static_cast<Money>(roll.total()),multiplier) :
                            rent(space,roll.total()),false);
        return p.score;
    }

private:
    const GameState& g;
    const PlayerState& who;
    const SetupRules& rules;
    const BoardDefinition& board;
    Money financing{};
    Money jail_value{};

    Projection initial() const {
        return {who.cash,g.bank().cash_reserve,{},who.completed_circuits!=0,false,false};
    }
    Money rent(SpaceId id,std::uint32_t total) const {
        try {return g.quote_ordinary_rent(id,total);}
        catch (const std::overflow_error&) {return money_max;}
    }
    void reward(Projection& p,Money amount,bool from_bank=true) const {
        if (from_bank && p.bank) {amount=std::min(amount,*p.bank);*p.bank-=amount;}
        p.cash=add_positive(p.cash,amount);
        benefit(p,amount);
    }
    void charge(Projection& p,Money amount,bool to_bank) const {
        if (amount>p.cash) {
            const auto capacity=p.bank ? std::min(financing,*p.bank) : financing;
            p.score.solvency=std::min(p.score.solvency,amount-p.cash>capacity ? -2000 : -1000);
            p.cash=0;
            // Do not reuse hypothetical liquidation capacity for a later
            // mandatory payment or claim to know a subsequent debt resolution.
            p.stopped=true;
        } else {
            p.cash-=amount;
            if (to_bank && p.bank) *p.bank=add_positive(*p.bank,amount);
        }
        benefit(p,-std::min(amount,score_limit));
    }
    Money projected_tax(Money cash,std::uint32_t rate) const {
        Money whole=0,remainder=0;
        const auto add=[&](Money value) {
            whole=add_positive(whole,multiply(value/100,rate));
            remainder+=(value%100)*rate;
            whole=add_positive(whole,remainder/100);
            remainder%=100;
        };
        add(cash);
        for (const auto& s:board.spaces()) {
            if (!s.deed || g.property(s.id).owner!=who.id) continue;
            add(s.deed->price);
            for (const auto& unit:g.property(s.id).development_costs) add(unit.cost);
        }
        return whole;
    }
    void salary(Projection& p,bool go) const {
        p.circuit=true;
        reward(p,rules.go_salary);
        if (go && rules.go_landing_bonus) reward(p,rules.go_salary);
    }
    Projection forward(Projection p,std::size_t from,std::size_t distance,DiceRoll roll,
                       std::uint32_t bonus,bool ordinary,bool cards) const {
        if (p.stopped) return p;
        const auto position=(from+distance)%board.spaces().size();
        const auto& target=board.at_position(position);
        if (from+distance>=board.spaces().size() && target.kind!=SpaceKind::go_to_jail)
            salary(p,target.kind==SpaceKind::go);
        if (ordinary && rules.snake_eyes_reward && roll.first==1U && roll.second==1U)
            reward(p,*rules.snake_eyes_reward);
        return landing(p,position,roll,bonus,0,cards);
    }
    Projection landing(Projection p,std::size_t pos,DiceRoll roll,std::uint32_t bonus,
                       std::uint32_t multiplier,bool cards) const {
        const auto& s=board.at_position(pos);
        if (s.deed) {
            const auto& deed=g.property(s.id);
            if (!deed.owner) {
                if ((!rules.first_circuit_required || p.circuit) && p.cash>=s.deed->price) {
                    // Option value, not compulsory expenditure: face value
                    // plus the opportunity to complete the group.
                    std::size_t others=0,owned=0;
                    for (const auto& m:board.spaces()) {
                        if (!m.deed || m.id==s.id || m.deed->group!=s.deed->group) continue;
                        ++others;
                        if (g.property(m.id).owner==who.id) ++owned;
                    }
                    benefit(p,s.deed->price/5 + (others!=0 && owned==others ? s.deed->price/2 :
                                                 owned!=0 ? s.deed->price/5 : 0));
                }
            } else if (deed.owner!=who.id && !deed.mortgage_principal &&
                       (rules.jailed_receive_rent || !g.player(*deed.owner).jailed)) {
                const auto fresh=s.kind==SpaceKind::utility &&
                    (rules.utility_roll_mode==UtilityRollMode::fresh || multiplier!=0);
                const auto total=fresh ? rules.dice_sides+1U : roll.total()+bonus;
                const auto amount=multiplier ?
                    (s.kind==SpaceKind::utility ? multiply(total,multiplier) : multiply(rent(s.id,total),multiplier)) :
                    rent(s.id,total);
                charge(p,amount,false);
            }
            return p;
        }
        switch (s.kind) {
        case SpaceKind::go_to_jail: benefit(p,jail_value);p.stopped=true;break;
        case SpaceKind::free_parking:
            if (rules.free_parking_tax_jackpot) reward(p,g.bank().parking_escrow,false);
            if (rules.free_parking_fixed_reward) reward(p,*rules.free_parking_fixed_reward);
            break;
        case SpaceKind::income_tax: case SpaceKind::luxury_tax: {
            const auto tax=effective_tax_rules(rules,board.taxes());
            Money amount=tax.luxury_tax;
            if (s.kind==SpaceKind::income_tax) {
                const auto proportional=projected_tax(p.cash,tax.income_percent);
                amount=rules.income_tax_mode==IncomeTaxMode::flat ? tax.income_flat :
                    rules.income_tax_mode==IncomeTaxMode::percentage ? proportional :
                    std::min(tax.income_flat,proportional);
            }
            charge(p,amount,!rules.free_parking_tax_jackpot);break;
        }
        case SpaceKind::chance: case SpaceKind::community_chest:
            if (cards) return expected_card(p,pos,roll,bonus,s.kind==SpaceKind::chance ?
                                             DeckKind::chance : DeckKind::community_chest);
            p.uncertain=true;break;
        default: break;
        }
        return p;
    }
    Projection expected_card(Projection p,std::size_t from,DiceRoll roll,std::uint32_t bonus,DeckKind kind) const {
        Money value=0;
        int risk=0;
        int count=0;
        // Only definitions and publicly held release cards, never order or RNG.
        for (const auto& c:g.deck(kind).definitions) {
            bool held=false;
            for (const auto& other:g.players())
                if (std::find(other.jail_cards.begin(),other.jail_cards.end(),JailReleaseCard{kind,c.id})!=other.jail_cards.end())
                    held=true;
            if (held) continue;
            auto q=p;
            using A=CardAction;
            const auto move=[&](std::size_t target,bool forwards,std::uint32_t multiplier) {
                if (forwards && target<=from && board.at_position(target).kind!=SpaceKind::go_to_jail) {
                    q.circuit=true;
                    if (c.collect_salary) salary(q,board.at_position(target).kind==SpaceKind::go);
                }
                q=landing(q,target,roll,bonus,multiplier,false);
            };
            switch (c.action) {
            case A::collect_bank: reward(q,c.amount);break;
            case A::collect_percent_cash: reward(q,percent(q.cash,c.amount));break;
            case A::pay_bank: charge(q,c.amount,true);break;
            case A::jail: benefit(q,jail_value);break;
            case A::release_card: benefit(q,rules.jail_fine/2);break;
            case A::forward: move(board.position_of(*c.target),true,0);break;
            case A::backward:
                move((from+board.spaces().size()-static_cast<std::size_t>(c.amount))%board.spaces().size(),false,0);break;
            case A::next_railroad: case A::next_utility:
                for (std::size_t step=1;step<=board.spaces().size();++step) {
                    const auto target=(from+step)%board.spaces().size();
                    if (board.at_position(target).kind==(c.action==A::next_railroad?SpaceKind::railroad:SpaceKind::utility)) {
                        move(target,true,static_cast<std::uint32_t>(c.amount));break;
                    }
                }
                break;
            case A::repairs: {
                Money cost=0;
                for (const auto& s:board.spaces()) {
                    if (!s.deed || g.property(s.id).owner!=who.id) continue;
                    const auto units=g.property(s.id).development_costs.size();
                    cost=add_positive(cost,units>rules.houses_before_hotel ? c.hotel_amount :
                                                          multiply(c.amount,static_cast<Money>(units)));
                }
                charge(q,cost,true);break;
            }
            case A::pay_each: case A::collect_each: case A::collect_percent_each: {
                Money amount=0;
                for (const auto& other:g.players()) {
                    if (!other.active || other.id==who.id) continue;
                    const auto due=c.action==A::collect_percent_each ? percent(other.cash,c.amount) : c.amount;
                    amount=add_positive(amount,c.action==A::pay_each ? due : std::min(other.cash,due));
                }
                if (c.action==A::pay_each) charge(q,amount,false);
                else reward(q,amount,false);
                break;
            }
            case A::pay_or_chance:
                // Further unknown card chains are deliberately neutral.
                break;
            }
            value+=q.score.value;
            risk+=q.score.solvency;
            ++count;
        }
        if (count!=0) p.score={risk/count,value/count};
        p.uncertain=true;
        return p;
    }
};

} // namespace

bool GameState::activate_luck(PlayerId id) {
    if (!rules_.advanced_controls_enabled) return false;
    const auto luck=signed_luck(player(id).advanced);
    if (luck==0) return false;
    const auto magnitude=static_cast<std::uint64_t>(luck<0 ? -luck : luck);
    return magnitude==100U || luck_rng_.uniform_below(100U)<magnitude;
}

void GameState::select_lucky_movement(PlayerId id,DiceRoll& roll,std::optional<SpeedFace>& speed) {
    if (!activate_luck(id)) return;
    const auto luck=signed_luck(player(id).advanced);
    const auto natural=describe(roll,speed);
    const Evaluator evaluator(*this,id);
    struct Candidate { DiceRoll dice; std::optional<SpeedFace> face; };
    std::vector<Candidate> ties;
    Score best{};
    for (std::uint32_t a=1;a<=rules_.dice_sides;++a)
        for (std::uint32_t b=1;b<=rules_.dice_sides;++b)
            for (unsigned face=1;face<=(speed?6U:1U);++face) {
                const Candidate c{{a,b},speed ? std::optional{static_cast<SpeedFace>(std::min(face,5U))} : std::nullopt};
                const auto score=evaluator.movement(c.dice,c.face);
                if (ties.empty() || (luck>0 ? score>best : score<best)) {best=score;ties.clear();}
                if (score==best) ties.push_back(c);
            }
    const auto& picked=ties[static_cast<std::size_t>(luck_rng_.uniform_below(ties.size()))];
    roll=picked.dice;speed=picked.face;
    audit(AuditKind::luck_intervention,id,player(id).jailed ? "luck.jail" : "luck.movement",
          natural,"luck="+std::to_string(luck)+"; "+describe(roll,speed));
}

DiceRoll GameState::select_lucky_utility(PlayerId id,SpaceId space,std::uint32_t multiplier,DiceRoll roll) {
    if (!activate_luck(id)) return roll;
    const auto luck=signed_luck(player(id).advanced);
    const Evaluator evaluator(*this,id);
    std::vector<DiceRoll> ties;
    Score best{};
    for (std::uint32_t a=1;a<=rules_.dice_sides;++a)
        for (std::uint32_t b=1;b<=rules_.dice_sides;++b) {
            const DiceRoll candidate{a,b};
            const auto score=evaluator.utility(space,multiplier,candidate);
            if (ties.empty() || (luck>0 ? score>best : score<best)) {best=score;ties.clear();}
            if (score==best) ties.push_back(candidate);
        }
    const auto picked=ties[static_cast<std::size_t>(luck_rng_.uniform_below(ties.size()))];
    audit(AuditKind::luck_intervention,id,"luck.utility",describe(roll,{}),
          "luck="+std::to_string(luck)+"; "+describe(picked,{}));
    return picked;
}

} // namespace property_game
