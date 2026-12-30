#include "property_game/application.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace property_game;
using namespace property_game::app;
using D = DecisionKind;

const char* action_name(D action) {
    switch (action) {
    case D::roll_order: return "Roll for order";
    case D::roll_movement: return "Roll dice";
    case D::choose_speed_destination: return "Choose destination";
    case D::resolve_space: return "Continue";
    case D::draw_card: return "Draw card";
    case D::resolve_owned: return "Resolve rent";
    case D::decline_purchase: return "Decline / auction";
    case D::purchase: return "Purchase";
    case D::tax_flat: return "Pay flat tax";
    case D::tax_percentage: return "Pay percentage tax";
    case D::resolve_tax: return "Pay tax";
    case D::card_pay: return "Pay card";
    case D::card_draw_chance: return "Draw Chance";
    case D::auction_pass: case D::building_pass: return "Pass";
    case D::auction_minimum_bid: case D::building_minimum_bid: return "Minimum bid";
    case D::trade_accept: return "Accept offer";
    case D::trade_reject: return "Reject offer";
    case D::debt_pay: return "Pay debt";
    case D::bankruptcy: return "Declare bankruptcy";
    case D::debt_liquidate: return "Liquidate buildings";
    case D::debt_mortgage: return "Mortgage";
    case D::mortgage_retain_all: return "Retain mortgages";
    case D::intervention_accept: return "Accept intervention";
    case D::intervention_cancel: return "Decline intervention";
    case D::build: return "Build";
    case D::redeem: return "Redeem";
    case D::funded_build: return "Mortgage and build";
    case D::debt_sell: return "Sell building";
    case D::trade_propose: case D::trade_counter: return "Trade";
    case D::attempt_rent_cheat: return "Attempt rent evasion";
    case D::challenge_rent_cheat: return "Resolve rent";
    case D::use_jail_card: return "Use jail card";
    case D::pay_jail_fine: return "Pay jail fine";
    case D::continue_turn: return "Continue turn";
    }
    return "Action";
}

void require(bool success) {
    if (!success) throw std::runtime_error(SDL_GetError());
}

void line(SDL_Renderer* renderer, float x, float y, const std::string& value) {
    require(SDL_RenderDebugText(renderer, x, y, value.c_str()));
}

GameState demo_game() {
    GameState game(make_us_board(), {},
        {{"Local player", ControllerKind::human, {}},
         {"Computer", ControllerKind::predefined_ai, "normal"}});
    game.enable_transaction_windows();
    return game;
}

// Diagnostic surface only, intentionally not the final board or toolkit.
void render(SDL_Renderer* renderer, const Controller& controller,
            const std::vector<DecisionAction>& actions, std::size_t selection,
            const std::string& message, const std::string& dice) {
    require(SDL_SetRenderDrawColor(renderer, 12, 18, 24, 255));
    require(SDL_RenderClear(renderer));
    require(SDL_SetRenderDrawColor(renderer, 103, 216, 188, 255));
    line(renderer, 16, 16, "PROPERTY TRADING - APPLICATION FOUNDATION");
    require(SDL_SetRenderDrawColor(renderer, 220, 230, 233, 255));
    line(renderer, 16, 36, "SPACE: roll/advance   UP/DOWN: select   ENTER: confirm");
    line(renderer, 16, 48, "F1-F5: speed   R: restart demo   ESC: quit");
    const auto view = snapshot(controller.game());
    float y = 72;
    for (const auto& p : view.players) {
        const auto row = p.name + "   " + controller.game().board().currency() +
            std::to_string(p.cash) + "   " +
            controller.game().board().by_id(p.location).name;
        line(renderer, 16, y, row);
        y += 16;
    }
    line(renderer, 16, 116, "Completed moves: " + std::to_string(view.completed_moves));
    line(renderer, 16, 130, "Dice: " + dice);
    line(renderer, 16, 144, "Last event: " + message);
    const auto context = decision_context(controller.game());
    // The rent notice must not disclose a pending cheat.
    if (view.finished) line(renderer, 16, 166, "Game finished. R: restart.");
    else if (controller.game().phase() == TurnPhase::awaiting_rent_challenge)
        line(renderer, 16, 166, "Resolving rent...");
    else if (context)
        line(renderer, 16, 166, "Decision: " + controller.game().player(context->actor).setup.name);
    if (actions.empty() && !view.finished) line(renderer, 16, 186, "Waiting...");
    const auto first = selection >= 8 ? selection - 7 : std::size_t{0};
    for (std::size_t i = first; i < actions.size() && i < first + 8; ++i) {
        const auto& action = actions[i];
        std::string label = i == selection ? "> " : "  ";
        label += action_name(action.kind);
        if (action.space) label += " " + controller.game().board().by_id(*action.space).name;
        if (action.amount) label += " " + std::to_string(*action.amount);
        line(renderer, 16, 186 + static_cast<float>(i - first) * 16, label);
    }
    require(SDL_RenderPresent(renderer));
}

int run(bool smoke) {
    require(SDL_Init(SDL_INIT_VIDEO));
    struct Quit { ~Quit() { SDL_Quit(); } } quit;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Property Trading - foundation", 1280, 720,
                         smoke ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE), SDL_DestroyWindow);
    require(window != nullptr);
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateRenderer(window.get(), smoke ? "software" : nullptr), SDL_DestroyRenderer);
    require(renderer != nullptr);
    require(SDL_SetRenderLogicalPresentation(renderer.get(), 640, 360, SDL_LOGICAL_PRESENTATION_LETTERBOX));
    if (!smoke) (void)SDL_SetRenderVSync(renderer.get(), 1);

    Controller controller(demo_game());
    std::string message = "New demo game";
    std::string dice = "-";
    std::size_t selection = 0;
    auto actions = controller.human_actions();
    if (smoke) {
        if (actions.empty() || !controller.submit(*decision_context(controller.game()), actions.front()))
            throw std::runtime_error("Smoke test could not dispatch first roll");
        const auto event = controller.take_event();
        if (!event || !event->dice) throw std::runtime_error("Smoke test did not receive dice event");
        render(renderer.get(), controller, {}, 0, message, "OK");
        std::cout << "SDL3 foundation smoke OK\n";
        return 0;
    }
    bool running = true;
    auto last = SDL_GetTicks();
    while (running) {
        const auto now = SDL_GetTicks();
        controller.update(now - last);
        last = now;
        while (const auto event = controller.take_event()) {
            message = event->action ? action_name(*event->action) : "Game clock updated";
            if (event->dice)
                dice = std::to_string(event->dice->first) + " + " + std::to_string(event->dice->second);
            selection = 0;
        }
        actions = controller.human_actions();
        if (selection >= actions.size()) selection = 0;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) running = false;
            if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat) continue;
            switch (event.key.key) {
            case SDLK_ESCAPE: running = false; break;
            case SDLK_R:
                controller.replace_game(demo_game());
                message = "New demo game"; dice = "-"; selection = 0; actions.clear(); break;
            case SDLK_UP: if (selection > 0) --selection; break;
            case SDLK_DOWN: if (selection + 1 < actions.size()) ++selection; break;
            case SDLK_F1: case SDLK_F2: case SDLK_F3: case SDLK_F4: case SDLK_F5: {
                auto preferences = controller.preferences();
                preferences.speed = static_cast<Speed>(event.key.key - SDLK_F1);
                controller.set_preferences(preferences);
                break;
            }
            case SDLK_SPACE: case SDLK_RETURN:
                if (!controller.ready()) controller.skip_delay();
                else if (!actions.empty()) {
                    const auto context = decision_context(controller.game());
                    // SPACE prefers non-destructive mandatory progress.
                    auto index = selection;
                    if (event.key.key == SDLK_SPACE) {
                        const auto next = std::find_if(actions.begin(), actions.end(), [](const auto& a) {
                            return a.kind == D::roll_order || a.kind == D::roll_movement ||
                                a.kind == D::continue_turn || a.kind == D::resolve_owned ||
                                a.kind == D::resolve_space || a.kind == D::draw_card ||
                                a.kind == D::resolve_tax || a.kind == D::debt_pay;
                        });
                        if (next == actions.end()) break;
                        index = static_cast<std::size_t>(next - actions.begin());
                    }
                    if (context && controller.submit(*context, actions[index])) actions.clear();
                }
                break;
            default: break;
            }
        }
        if (running) render(renderer.get(), controller, actions, selection, message, dice);
        SDL_Delay(8); // Frame pacing only; no game action sleeps.
    }
    return 0;
}
} // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc == 1) return run(false);
        if (argc == 2 && std::string_view(argv[1]) == "--smoke-test") return run(true);
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << "Usage: property-game-gui [--smoke-test | --help]\n";
            return 0;
        }
        std::cerr << "Unknown argument\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "Graphical application: " << e.what() << '\n';
        return 1;
    }
}
