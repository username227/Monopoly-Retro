#include "property_game/application.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "retro_ui.hpp"
#include "app_icon.hpp"
#include "preferences.hpp"
#include "board_view.hpp"
#include "board_art.hpp"
#include "new_game.hpp"
#include "sound.hpp"
#include "save_browser.hpp"
#include "statistics_view.hpp"
#include "update_version.hpp"
#ifdef _WIN32
#include "windows_update.hpp"
#include "property_game/version.hpp"
#include <future>
#include <chrono>
#endif
#include <limits>
#include "property_game/save_game.hpp"

#include <algorithm>
#include <iterator>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <cmath>
#include <charconv>
#include <optional>
#include <vector>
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
    case D::auction_minimum_bid: case D::building_minimum_bid: return "Bid";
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
    case D::trade_propose: return "Trade offer";
    case D::trade_counter: return "Counteroffer";
    case D::attempt_rent_cheat: return "Attempt rent evasion";
    case D::challenge_rent_cheat: return "Resolve rent";
    case D::use_jail_card: return "Use jail card";
    case D::pay_jail_fine: return "Pay jail fine";
    case D::continue_turn: return "Continue turn";
    }
    return "Action";
}

using retro::require;
GameState demo_game() {
    GameState game(make_us_board(), {},
        {{"Local player", ControllerKind::human, {}},
         {"Computer", ControllerKind::predefined_ai, "normal"}});
    game.enable_transaction_windows();
    return game;
}

using retro::Command;
using retro::Settings;
using retro::Ui;
struct MenuItem { std::string_view label; std::string_view later; std::optional<Command> command{}; };
struct Menu { std::string_view label; std::vector<MenuItem> items; };
const std::array<Menu,7> menus{{
    {"Game",{{"New Game",{},Command::new_game},{"Continue",{}},{"Load",{},Command::load},
        {"Save",{},Command::save},{"Save As",{},Command::save_as},{"Quit",{}},{"End solo play",{}},{"Quick Save",{},Command::quick_save},{"Quick Load",{},Command::quick_load},{"Resign current player",{}}}},
    {"Rules",{{"Current rules",{}},{"New Game rules",{}},{"Presets",{}},{"Advanced Game Controls",{}},{"Edit current rules",{}}}},
    {"Players",{{"Profiles",{}},{"Portfolios",{}},{"AI configuration",{}},{"Controller substitution",{}}}},
    {"Property",{{"Construction",{}},{"Mortgages",{}},{"Trading",{}},{"Property information",{}}}},
    {"Statistics",{{"Current game",{}},{"Historical statistics",{}},{"Game history",{}}}},
    {"Options",{{"Display",{}},{"Sound",{}},{"Animations",{}},{"Pacing",{}},{"Shortcuts",{}},{"Fast Mode",{},Command::fast_mode},{"Autosave",{}}}},
    {"Help",{{"Rules",{}},{"Controls",{},Command::help},{"Cheating mechanics",{}},{"About",{}}
#ifdef _WIN32
        ,{"Check for Updates...",{}},{"Toggle automatic updates",{}}
#endif
    }}
}};
enum class Modal { startup,save_browser,save_confirm,unsaved,none,display,sound,animation,pacing,shortcuts,help,about,notice,purchase_warning,portfolio,new_game,current_rules,edit_rules,transaction,trade_response,trade_receipt,profiles,substitution,victory,current_statistics,historical_statistics,game_history,advanced,ai_configuration,cheating_help,resign };
enum class FileAction { new_game,quit,load,quick_load,continue_game,save,save_as,quick_save };
// Trade windows occupy only the white board interior, including at the
// minimum logical canvas. Keep the editing and reviewing controls aligned.
struct TradeLayout {
    SDL_FRect rect;
    float x,y,width,half,right,footer;
    explicit TradeLayout(retro::Canvas canvas) {
        const auto a=retro::board_layout(canvas).interior;
        rect={a.x+4,a.y+4,a.w-8,a.h-8};
        x=rect.x+6;y=rect.y+27;width=rect.w-12;
        half=(width-6)/2;right=x+half+6;footer=rect.y+rect.h-28;
    }
};
struct Shell {
    SDL_Window* window;
    SDL_Renderer* renderer;
    Ui ui;
    Settings settings;
    Controller controller;
    retro::NewGameScreen setup;
    retro::Appearance appearance;
    std::filesystem::path save_root,current_save;
    std::vector<retro::SaveEntry> save_entries;
    std::vector<std::string> save_details;
    std::size_t save_selection{},save_offset{},save_detail_offset{};
    std::string save_name,save_status;
    bool saving{},delete_confirmation{},confirm_from_browser{},dirty{true},auto_due{},auto_failed{};
    std::filesystem::path confirmed_path;
    std::optional<FileAction> pending_file,after_save;
#ifdef _WIN32
    std::future<retro::update::Result> update_job;
    std::optional<retro::update::Result> update_result;
    bool update_manual{},update_downloading{};
#endif
    std::uint64_t session_elapsed{},last_auto_move{},last_auto_time{};
    bool auto_final_written{};
    std::optional<std::uint64_t> competitive_elapsed;
    bool history_recorded{},history_time_captured{},recovery_mode{};
    std::uint64_t history_retry_at{};
    std::string history_error;
    HistoryListing history;
    std::size_t stats_player{},stats_offset{},history_category{},history_board{},history_selected{},history_offset{},history_detail_offset{},victory_offset{};
    std::string history_status;

    std::optional<GameState> setup_preview;
    bool started{true};
    retro::Canvas canvas{800,600};
    int render_width{},render_height{},render_scale{};
    std::string message{"New demo game"}, notice, binding_status, card_text;
    std::vector<std::string> purchase_warning;
    std::optional<DiceRoll> dice;
    std::optional<PlayerId> dice_roller;
    retro::Effects effects;
    std::optional<PlayerId> pending_jail_sound;
    struct GoArrival {GoCredit credit;Money cash_after;};
    std::optional<GoArrival> pending_go;
    struct CardView {DeckKind deck;std::string player,text;};
    std::optional<CardView> card_view;
    struct RentEvasionResult {Money amount;bool caught,unpaid;};
    std::optional<RentEvasionResult> rent_evasion_result;
    std::size_t card_offset{};
    struct Bill {RentPayment payment;std::uint64_t elapsed{};};
    std::optional<Bill> bill;
    struct SalaryBill {GoCredit credit;std::uint64_t elapsed{};};
    static constexpr std::uint64_t salary_bill_ms=1200;
    std::optional<SalaryBill> go_bill;
    std::optional<SpaceId> selected_space;
    std::optional<PlayerId> portfolio_player;
    struct Substitution {PlayerId id;ControllerKind kind;AiDifficulty difficulty;};
    std::optional<Substitution> pending_substitution;
    std::size_t substitute_seat{},substitute_difficulty{1};
    std::string substitute_status;
    bool pending_rule_editor{},pending_advanced_editor{};
    std::size_t advanced_seat{},advanced_field{},advanced_choice{};
    std::string advanced_value,advanced_status;
    bool advanced_confirm{};
    SetupRules rule_draft;
    std::optional<RuleChangePreview> rule_preview;
    std::size_t rule_category{},rule_selection{},rule_offset{},rule_review_offset{};
    std::string rule_value,rule_status;
    std::vector<std::string> game_log{"New demo game"};
    // The engine commits a move before animation. Keep its presentation
    // separate until the displayed token (and dice, if animated) has arrived.
    struct ArrivalLog {std::vector<std::string> lines;std::optional<SpaceId> destination;};
    std::optional<ArrivalLog> arrival_log;
    std::size_t detail_offset{},log_offset{},portfolio_offset{};
    bool log_follow{true};
    std::size_t selection{}, action_offset{}, help_offset{}, shortcut_index{}, shortcut_offset{};
    std::optional<std::size_t> open_menu;
    std::size_t menu_row{};
    bool menu_key{}, top_hover{}, running{true}, capture{};
    std::size_t transaction_actor{},transaction_selection{},transaction_offset{};
    std::optional<D> financial_mode;
    std::vector<SpaceId> financial_deeds;
    std::string financial_status;
    std::size_t trade_peer{},trade_offered{},trade_requested{},trade_offer_offset{},trade_request_offset{};
    std::size_t trade_review_left{},trade_review_right{},trade_finance_left{},trade_finance_right{};
    std::string trade_offer_cash{"0"},trade_request_cash{"0"},trade_status;
    TradeTerms trade_draft{};
    std::optional<TradePreview> trade_preview;
    struct TradeReceipt {TradePreview preview;std::vector<PropertyView> before;};
    std::optional<TradeReceipt> trade_receipt;
    std::optional<std::uint64_t> shown_trade;
    std::optional<std::uint64_t> explained_trade;
    std::string trade_explanation;
    bool counter_draft{};
    std::optional<DecisionContext> bid_context;
    std::optional<Money> bid_minimum;
    std::optional<SpaceId> bid_space;
    std::string bid_text, finance_message;
    std::optional<BankruptcyPreview> bankruptcy_confirmation;
    std::size_t bankruptcy_offset{};

    Modal modal{Modal::none};
    bool victory_acknowledged{};
    std::vector<DecisionAction> actions;
    Shell(SDL_Window* w,SDL_Renderer* r,Settings s,std::filesystem::path directory={}):
        window(w),renderer(r),ui(r),settings(std::move(s)),controller(demo_game(),settings.gameplay,TurnFlow::interactive),setup(directory),save_root(directory.empty()?std::filesystem::path{}:directory/"saves") {}
    void resize() {
        int w{},h{};require(SDL_GetRenderOutputSize(renderer,&w,&h));
        if(w<=0 || h<=0) return;
        canvas=retro::logical_canvas(w,h,settings.scale);
        require(SDL_SetRenderLogicalPresentation(renderer,canvas.width,canvas.height,SDL_LOGICAL_PRESENTATION_LETTERBOX));
        render_width=w;render_height=h;render_scale=settings.scale;
    }
    void resize_if_needed() {
        int w{},h{};require(SDL_GetRenderOutputSize(renderer,&w,&h));
        if(w>0&&h>0&&(w!=render_width||h!=render_height||settings.scale!=render_scale)) resize();
    }
    void window_state() {
        if(!settings.remember_window_mode(SDL_GetWindowFlags(window))) return;
        int w{},h{};if(SDL_GetWindowSize(window,&w,&h)) {settings.width=w;settings.height=h;}
        int x{},y{};if(SDL_GetWindowPosition(window,&x,&y)) {settings.x=x;settings.y=y;settings.positioned=true;}
    }
    [[nodiscard]] bool fullscreen_active() const {
        return settings.fullscreen||(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN)!=0;
    }
    void set_fullscreen(bool enabled) {
        if(enabled&&!fullscreen_active()) window_state();
        // Finish queued rendering before changing the native drawable, then
        // synchronize the async fullscreen request before using its geometry.
        require(SDL_FlushRenderer(renderer));
        if(SDL_SetWindowFullscreen(window,enabled)) {
            settings.fullscreen=enabled;
            (void)SDL_SyncWindow(window);
            resize();
        } else {notice=SDL_GetError();show(Modal::notice);}
    }
    void set_fullscreen() {set_fullscreen(!fullscreen_active());}
    void show(Modal m) {
        if(modal==Modal::transaction&&m!=Modal::transaction) controller.close_transaction();
        if(m!=Modal::trade_receipt) trade_receipt.reset();
        if(m!=Modal::purchase_warning) purchase_warning.clear();
        modal=m;open_menu.reset();menu_key=false;capture=false;ui.reset_focus();help_offset=0;
    }
    void close() {
        if(modal!=Modal::none) show(Modal::none);
        else {open_menu.reset();menu_key=false;ui.reset_focus();}
    }
    void clear_presentation(std::string label) {
        competitive_elapsed.reset();history_recorded=false;history_time_captured=false;history_retry_at=0;history_error.clear();recovery_mode=false;victory_offset=0;
        victory_acknowledged=false;message=std::move(label);dice.reset();dice_roller.reset();card_view.reset();rent_evasion_result.reset();card_offset=0;bill.reset();go_bill.reset();pending_jail_sound.reset();pending_go.reset();selected_space.reset();portfolio_player.reset();
        pending_substitution.reset();pending_rule_editor=pending_advanced_editor=false;rule_preview.reset();arrival_log.reset();game_log={message};detail_offset=log_offset=portfolio_offset=0;log_follow=true;
        selection=action_offset=0;actions.clear();card_text.clear();shown_trade.reset();explained_trade.reset();trade_explanation.clear();bid_context.reset();bid_minimum.reset();bid_space.reset();bid_text.clear();finance_message.clear();bankruptcy_confirmation.reset();close();
    }
    void restart() {
        controller.replace_game(demo_game());appearance={};started=true;clear_presentation("New demo game");reset_save_tracking();
    }
    void open_setup() {setup.open();setup_preview.reset();show(Modal::new_game);}
    void cancel_setup() {
        if(!setup.cancel_page(ui)) {close();if(!started) {if(has_saves()) show(Modal::startup);else running=false;}}
    }
    void recover_overflow(const std::overflow_error& error) {
        controller.pause_after_error();
        recovery_mode=true;dirty=true;actions.clear();pending_file.reset();
        pending_jail_sound.reset();pending_go.reset();go_bill.reset();bill.reset();
        notice=std::string("Numeric limit reached: ")+error.what()+
            ". Gameplay paused. Save the game, load another game, or resume after correcting the situation.";
        flush_arrival_log();
        add_log(notice);
        show(Modal::notice);
    }
    bool purchase_short_of_cash() const {
        const auto& game=controller.game();
        const auto context=decision_context(game);
        if(!context||!game.pending_landing()||
           game.player(context->actor).setup.controller!=ControllerKind::human||
           !std::any_of(actions.begin(),actions.end(),[](const auto& action){return action.kind==D::decline_purchase;}))
            return false;
        const auto& space=game.board().by_id(game.pending_landing()->space);
        return space.deed&&game.player(context->actor).cash<space.deed->price;
    }
    bool submit_kind(D kind) {
        const auto it=std::find_if(actions.begin(),actions.end(),[&](const auto& a){return a.kind==kind;});
        const auto context=decision_context(controller.game());
        if(it==actions.end()&&kind==D::purchase&&context&&purchase_short_of_cash()) {
            const auto& game=controller.game();
            const auto& space=game.board().by_id(game.pending_landing()->space);
            const auto cash=game.player(context->actor).cash, price=space.deed->price;
            const auto money=[&](Money amount){return game.board().currency()+std::to_string(amount);};
            purchase_warning={space.name,"","Purchase price: "+money(price),
                "Available cash: "+money(cash),"Additional cash needed: "+money(price-cash),
                "","Mortgage properties to raise the required funds."};
            show(Modal::purchase_warning);
            return false; // No engine action; retain the pending purchase.
        }
        if(it==actions.end()||!context) return false;
        if(kind==D::trade_accept||kind==D::trade_reject) {
            if(!shown_trade||!controller.respond_trade(context->actor,*shown_trade,kind==D::trade_accept)) return false;
        } else if(!controller.submit(*context,*it)) return false;
        actions.clear();return true;
    }
    void dispatch(bool safe) {
        try {dispatch_impl(safe);}
        catch(const std::overflow_error& error) {recover_overflow(error);}
    }
    void dispatch_impl(bool safe) {
        if(safe) {if(controller.advance()) {actions.clear();dirty=true;}return;}
        if(actions.empty()) return;
        const auto context=decision_context(controller.game());
        if(context&&controller.submit(*context,actions[std::min(selection,actions.size()-1)])) actions.clear();
    }
    // Contextual accelerators are offered only for actual, currently legal
    // decisions. Ordinary turns, modal editing and AI turns never use them.
    std::optional<SDL_Keycode> decision_shortcut(D kind) const {
        const auto& game=controller.game();
        if(game.phase()==TurnPhase::awaiting_roll&&game.current_player()&&game.player(*game.current_player()).jailed) {
            if(kind==D::roll_movement) return SDLK_R;
            if(kind==D::pay_jail_fine) return SDLK_P;
            if(kind==D::use_jail_card) return SDLK_C;
        }
        if(game.phase()==TurnPhase::awaiting_landing) {
            if(kind==D::tax_flat) return SDLK_F;
            if(kind==D::tax_percentage) return SDLK_P;
        }
        return std::nullopt;
    }
    struct Binary {std::string question;D yes,no;std::string yes_label{"Yes (Y)"},no_label{"No (N)"};};
    std::optional<Binary> binary_choice() const {
        const auto has=[&](D kind){return std::any_of(actions.begin(),actions.end(),[&](const auto& a){return a.kind==kind;});};
        const auto& g=controller.game();
        if(has(D::decline_purchase)&&g.pending_landing()) {
            const auto& space=g.board().by_id(g.pending_landing()->space);
            return Binary{"Purchase "+space.name+" for "+g.board().currency()+std::to_string(space.deed->price)+"?"+(!has(D::purchase)?" Raise cash using Mortgage/Unmortgage.":"")+(g.rules().auctions_enabled?" No starts auction.":""),
                D::purchase,D::decline_purchase};
        }
        if(has(D::trade_reject)&&g.pending_trade()) {
            const auto& terms=g.pending_trade()->preview.terms;
            const auto bundle=[&](const TradeBundle& b) {
                std::string text=g.board().currency()+std::to_string(b.cash);
                for(const auto id:b.deeds) text+=", "+g.board().by_id(id).name;
                if(!b.jail_cards.empty()) text+=", "+std::to_string(b.jail_cards.size())+" jail card(s)";
                return text;
            };
            return Binary{g.player(terms.proposer).setup.name+" offers: "+bundle(terms.offered)+
                "; requests: "+bundle(terms.requested)+". Accept trade?",D::trade_accept,D::trade_reject};
        }
        if(has(D::intervention_cancel)) return Binary{"Accept the proposed stalemate intervention?",D::intervention_accept,D::intervention_cancel};
        if(has(D::card_pay)&&has(D::card_draw_chance))
            return Binary{card_text+" Pay instead of drawing Chance?",D::card_pay,D::card_draw_chance,"Pay (Y)","Draw (N)"};
        return std::nullopt;
    }
    void reset_trade_draft() {
        trade_peer=trade_offered=trade_requested=trade_offer_offset=trade_request_offset=0;
        trade_review_left=trade_review_right=trade_finance_left=trade_finance_right=0;
        trade_offer_cash=trade_request_cash="0";trade_status.clear();trade_preview.reset();
        trade_draft={};counter_draft=false;
    }
    bool incoming_trade() const {
        const auto& game=controller.game();
        return game.pending_trade()&&game.player(game.pending_trade()->preview.terms.recipient).setup.controller==ControllerKind::human;
    }
    void show_trade_response() {
        if(!incoming_trade()) return;
        reset_trade_draft();shown_trade=controller.game().pending_trade()->id;
        if(explained_trade==shown_trade) trade_status=trade_explanation;
        show(Modal::trade_response);
    }
    void start_counter() {
        if(!incoming_trade()) return;
        const auto& original=controller.game().pending_trade()->preview.terms;
        trade_draft={original.recipient,original.proposer,original.requested,original.offered,original.mortgage_choices};
        trade_offer_cash=std::to_string(trade_draft.offered.cash);
        trade_request_cash=std::to_string(trade_draft.requested.cash);
        trade_offered=trade_requested=trade_offer_offset=trade_request_offset=0;
        trade_review_left=trade_review_right=trade_finance_left=trade_finance_right=0;trade_preview.reset();trade_status.clear();counter_draft=true;ui.reset_focus();
    }
    void answer_trade(bool accept) {
        if(!incoming_trade()||!shown_trade) return;
        const auto& offer=*controller.game().pending_trade();
        if(controller.respond_trade(offer.preview.terms.recipient,*shown_trade,accept)) close();
        else trade_status="The offer is no longer available";
    }
    void reset_financial_deeds(PlayerId actor) {
        financial_deeds.clear();
        const auto& game=controller.game();
        const bool construction=controller.open_transaction()==TransactionKind::construction;
        for(const auto& space:game.board().spaces()) {
            if(!space.deed||game.property(space.id).owner!=actor) continue;
            if(construction) {
                if(space.kind!=SpaceKind::street) continue;
                const bool complete=std::all_of(game.board().spaces().begin(),game.board().spaces().end(),[&](const auto& peer) {
                    return !peer.deed||peer.deed->group!=space.deed->group||game.property(peer.id).owner==actor;
                });
                // A nonstandard construction rule or existing buildings must remain usable.
                if(!complete&&game.rules().require_complete_group&&game.property(space.id).development_costs.empty()) continue;
            }
            financial_deeds.push_back(space.id);
        }
        std::stable_sort(financial_deeds.begin(),financial_deeds.end(),[&](SpaceId left,SpaceId right) {
            const auto group=[&](SpaceId id){return game.board().by_id(id).deed->group;};
            return group(left)<group(right);
        });
        transaction_selection=transaction_offset=0;financial_status.clear();
    }
    static char property_key(std::size_t index) {
        return index<26?static_cast<char>('A'+index):static_cast<char>('1'+index-26);
    }
    void apply_financial(std::size_t index) {
        if(!financial_mode||index>=financial_deeds.size()||!controller.open_transaction()) return;
        const auto actors=controller.transaction_actors(*controller.open_transaction());
        if(transaction_actor>=actors.size()) return;
        transaction_selection=index;
        const auto actor=actors[transaction_actor];
        const DecisionAction action{*financial_mode,financial_deeds[index]};
        if(const auto error=controller.transaction_error(actor,action)) financial_status=*error;
        else if(controller.submit_transaction(actor,action)) {
            financial_status=std::string(action_name(action.kind))+" - "+controller.game().board().by_id(*action.space).name;
            if(!controller.open_transaction()) close();
        } else financial_status="Transaction no longer available";
    }
    void open_transaction_dialog() {
        transaction_actor=transaction_selection=transaction_offset=0;reset_trade_draft();
        financial_mode.reset();financial_deeds.clear();financial_status.clear();
        if(const auto kind=controller.open_transaction();kind&&*kind!=TransactionKind::trade) {
            const auto actors=controller.transaction_actors(*kind);
            if(!actors.empty()) reset_financial_deeds(actors.front());
            if(!transaction_boundary(controller.game().phase()))
                financial_mode=*kind==TransactionKind::construction?D::debt_sell:D::debt_mortgage;
        }
        show(Modal::transaction);
    }
    void transaction_request(TransactionKind kind) {
        controller.request_transaction(kind);
        if(controller.open_transaction()) {
            open_transaction_dialog();
        }
    }
    void toggle_fast_mode() {
        controller.set_fast_mode(!controller.fast_mode());
        if(controller.fast_mode()) {
            if(modal==Modal::trade_receipt) close();
            bill.reset();go_bill.reset();pending_jail_sound.reset();
            if(!controller.waiting_for_card_ack()) card_view.reset();
        }
        effects.configure(controller.effective_preferences());
    }
    void toggle_pause() {
        if(recovery_mode) {recovery_mode=false;controller.request_pause(false);return;}
        controller.request_pause(!controller.paused()&&!controller.pause_pending());
    }
    void command(Command c) {
        switch(c) {
        case Command::advance: if(modal==Modal::none&&!open_menu) dispatch(true);break;
        case Command::cancel: if(modal==Modal::startup) running=false;else if(modal==Modal::save_confirm) cancel_file_confirmation();else if(modal==Modal::save_browser||modal==Modal::unsaved||(modal==Modal::notice&&!started)) cancel_file_dialog();else if(modal==Modal::victory) {if(victory_acknowledged) close();}else if(modal==Modal::edit_rules&&rule_preview) {rule_preview.reset();ui.reset_focus();}else if(modal==Modal::new_game) cancel_setup();else if(modal==Modal::profiles) {if(!setup.cancel_page(ui)) close();}else if(modal==Modal::trade_response&&counter_draft) show_trade_response();else close();break;
        case Command::menu:
            if(modal==Modal::none) {menu_key=!menu_key;open_menu=menu_key?std::optional<std::size_t>{0}:std::nullopt;menu_row=0;ui.reset_focus();if(open_menu) ui.set_focus("menu-item0");}
            break;
        case Command::new_game: request_file(FileAction::new_game);break;
        case Command::fullscreen: set_fullscreen();break;
        case Command::help: show(Modal::help);break;
        case Command::pause: toggle_pause();break;
        case Command::fast_mode: toggle_fast_mode();break;
        case Command::load:request_file(FileAction::load);break;
        case Command::save:request_file(FileAction::save);break;
        case Command::save_as:request_file(FileAction::save_as);break;
        case Command::quick_save:request_file(FileAction::quick_save);break;
        case Command::quick_load:request_file(FileAction::quick_load);break;
        case Command::count: break;
        }
    }
    void menu_action(std::size_t menu,std::size_t row) {
        const auto& item=menus[menu].items[row];
        close();
        if(!item.later.empty()) {notice=std::string(item.label)+" is planned for checkpoint "+std::string(item.later)+".";show(Modal::notice);}
        else if(item.command) command(*item.command);
        else if(menu==0 && row==5) request_file(FileAction::quit);
        else if(menu==0 && row==1) {if(!started) request_file(FileAction::continue_game);}
        else if(menu==0 && row==6) {if(controller.game().solo_playing()&&controller.ready()&&controller.game().can_continue_solo()) show(Modal::victory);else {notice="End solo play at the next pre-roll boundary.";show(Modal::notice);}}
        else if(menu==0&&row==9) {
            if(can_resign()) show(Modal::resign);
            else {notice="Only the current human player can resign before rolling.";show(Modal::notice);}
        }
        else if(menu==1&&row==0) show(Modal::current_rules);
        else if(menu==1&&row==3) request_advanced_editor();
        else if(menu==1&&row==4) request_rule_editor();
        else if(menu==1&&(row==1||row==2)) request_file(FileAction::new_game);
        else if(menu==2 && row==0) {
            setup.open_profiles();
            show(Modal::profiles);
        } else if(menu==2 && row==2) show(Modal::ai_configuration);
        else if(menu==2 && row==3) {
            substitute_seat=0;substitute_difficulty=1;substitute_status.clear();show(Modal::substitution);
        } else if(menu==2 && row==1) {
            portfolio_player=controller.game().current_player().value_or(controller.game().players().front().id);
            portfolio_offset=0;show(Modal::portfolio);
        } else if(menu==3 && row<3) transaction_request(static_cast<TransactionKind>(row));
        else if(menu==3 && row==3) ui.set_focus("deed-info");
        else if(menu==4) {
            if(row==0) {stats_player=stats_offset=0;show(Modal::current_statistics);}
            else open_history(row==1?Modal::historical_statistics:Modal::game_history);
        }
        else if(menu==5&&row==6) toggle_autosave();
        else if(menu==5) {
            constexpr std::array options{Modal::display,Modal::sound,Modal::animation,Modal::pacing,Modal::shortcuts};
            show(options[row]);
        } else if(menu==6 && row==0) show(Modal::current_rules);
        else if(menu==6 && row==2) show(Modal::cheating_help);
        else if(menu==6 && row==3) show(Modal::about);
#ifdef _WIN32
        else if(menu==6&&row==4) start_update_check(true);
        else if(menu==6&&row==5) {
            settings.automatic_updates=!settings.automatic_updates;
            (void)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"Monopoly Retro",
                settings.automatic_updates?"Automatic update checks enabled.":"Automatic update checks disabled.",window);
        }
#endif
    }
    bool auction_screen() const {
        const auto phase=controller.game().phase();
        return phase==TurnPhase::awaiting_auction||phase==TurnPhase::awaiting_building_auction;
    }
    bool debt_screen() const {
        const auto phase=controller.game().phase();
        return phase==TurnPhase::awaiting_debt||phase==TurnPhase::awaiting_jail_fine;
    }
    bool finance_screen() const {return !recovery_mode&&(auction_screen()||debt_screen());}
    std::optional<Money> minimum_auction_bid() const {
        const auto& game=controller.game();
        return game.auction()?game.minimum_bid():game.minimum_building_bid();
    }
    void refresh_bid() {
        const auto& game=controller.game();
        if(!auction_screen()) {bid_context.reset();bid_minimum.reset();bid_space.reset();return;}
        const auto context=decision_context(game);
        const auto minimum=minimum_auction_bid();
        const auto space=game.auction()?std::optional<SpaceId>{game.auction()->space}:
            std::optional<SpaceId>{game.building_auction()->remaining.front().space};
        if(context!=bid_context||minimum!=bid_minimum||space!=bid_space) {
            bid_context=context;bid_minimum=minimum;bid_space=space;
            bid_text=minimum?std::to_string(*minimum):"";finance_message.clear();
            if(modal==Modal::none) ui.reset_focus();
        }
    }
    void place_bid(bool minimum) {
        refresh_bid();
        if(!bid_context||!bid_minimum) return;
        try {
            const auto amount=minimum?*bid_minimum:trade_cash(bid_text);
            if(controller.submit_bid(*bid_context,amount)) {actions.clear();finance_message.clear();ui.reset_focus();}
            else finance_message="Bid must meet the minimum and available cash.";
        } catch(const std::logic_error& e) {finance_message=e.what();}
    }
    void ask_bankruptcy() {
        const auto ctx=decision_context(controller.game());
        if(!ctx||!debt_screen()||!controller.ready()||controller.paused()||
            controller.game().player(ctx->actor).setup.controller!=ControllerKind::human) return;
        try {bankruptcy_confirmation=controller.game().preview_bankruptcy(ctx->actor);bankruptcy_offset=0;ui.reset_focus();ui.set_focus("bankruptcy-no");}
        catch(const std::logic_error& e) {finance_message=e.what();}
        catch(const std::overflow_error& e) {finance_message=e.what();}
    }
    void answer_bankruptcy(bool confirm) {
        if(!bankruptcy_confirmation) return;
        if(confirm) {
            const auto ctx=decision_context(controller.game());
            if(!ctx||!controller.confirm_bankruptcy(*ctx,*bankruptcy_confirmation)) finance_message="Bankruptcy terms changed.";
            else {actions.clear();finance_message.clear();}
        }
        bankruptcy_confirmation.reset();ui.reset_focus();
    }
    bool keyboard(const SDL_KeyboardEvent& e) {
        // Repeated editing keys must reach the field; other controls retain single-press activation.
        if(e.repeat) return e.key==SDLK_ESCAPE || !ui.editing() || capture;
        if(recovery_mode) {
            for(const auto c:{Command::new_game,Command::load,Command::save,Command::save_as,Command::quick_save,Command::quick_load})
                if(retro::chord(e)==settings.shortcuts[static_cast<std::size_t>(c)]) {command(c);return true;}
            if(e.key==SDLK_ESCAPE) {command(Command::cancel);return true;}
            if(modal!=Modal::none) return false;
            // Ordinary gameplay is frozen; only a deliberate resume re-enables it.
            if(retro::chord(e)==settings.shortcuts[static_cast<std::size_t>(Command::pause)]) {toggle_pause();return true;}
            if(e.key==SDLK_SPACE) return true;
        }
        if(!capture&&retro::chord(e)==settings.shortcuts[static_cast<std::size_t>(Command::fast_mode)]) {
            toggle_fast_mode();return true;
        }
        if(!recovery_mode&&!capture&&(rent_evasion_result||controller.game().pending_rent_decision()||controller.game().pending_rent_challenge()||
            controller.waiting_for_card_ack()||modal==Modal::trade_response||modal==Modal::victory)) {
            for(const auto c:{Command::new_game,Command::load,Command::save,Command::save_as,Command::quick_save,Command::quick_load})
                if(retro::chord(e)==settings.shortcuts[static_cast<std::size_t>(c)]) {command(c);return true;}
        }
        if(!recovery_mode&&rent_evasion_result) {
            if(e.key==SDLK_SPACE||e.key==SDLK_RETURN||
               retro::chord(e)==settings.shortcuts[static_cast<std::size_t>(Command::advance)]) {
                rent_evasion_result.reset();ui.reset_focus();
            } else if(e.key==SDLK_F11) set_fullscreen();
            else if(e.key==SDLK_ESCAPE&&fullscreen_active()) set_fullscreen(false);
            else if(e.key==SDLK_TAB) return false;
            return true;
        }
        if(!recovery_mode&&controller.game().pending_rent_decision()) {
            if(e.key==SDLK_SPACE) (void)submit_kind(D::resolve_owned);
            else if(e.key==SDLK_C) (void)submit_kind(D::attempt_rent_cheat);
            else if(e.key==SDLK_F11) set_fullscreen();
            else if(e.key==SDLK_ESCAPE&&fullscreen_active()) set_fullscreen(false);
            else if(retro::chord(e)==settings.shortcuts[static_cast<std::size_t>(Command::pause)]) toggle_pause();
            else if(e.key==SDLK_TAB||e.key==SDLK_RETURN) return false; // keyboard focus in decision dialog
            return true;
        }
        if(!recovery_mode&&e.key==SDLK_SPACE&&controller.game().pending_rent_challenge()) {
            (void)controller.advance();
            return true;
        }
        if(!recovery_mode&&controller.waiting_for_card_ack()) {
            if(e.key==SDLK_SPACE||retro::chord(e)==settings.shortcuts[static_cast<std::size_t>(Command::advance)]) {
                if(controller.acknowledge_card()) card_view.reset();
            } else if(e.key==SDLK_F11) set_fullscreen();
            else if(e.key==SDLK_ESCAPE&&fullscreen_active()) set_fullscreen(false);
            else if(e.key==SDLK_UP||e.key==SDLK_DOWN||e.key==SDLK_PAGEUP||e.key==SDLK_PAGEDOWN||e.key==SDLK_RETURN||e.key==SDLK_TAB)
                return false; // Card text navigation or focused Continue.
            return true;
        }
        if(ui.editing() && (e.key==SDLK_BACKSPACE||e.key==SDLK_DELETE||e.key==SDLK_LEFT||e.key==SDLK_RIGHT||
            e.key==SDLK_HOME||e.key==SDLK_END||((e.mod&SDL_KMOD_CTRL)!=0 &&
            (e.key==SDLK_A||e.key==SDLK_C||e.key==SDLK_X||e.key==SDLK_V)))) return false;
        if(capture) {
            const auto c=retro::chord(e);
            if(shortcut_index!=static_cast<std::size_t>(Command::cancel) &&
                c==settings.shortcuts[static_cast<std::size_t>(Command::cancel)]) {capture=false;binding_status="Shortcut change cancelled";return true;}
            if(settings.bind(static_cast<Command>(shortcut_index),c)) {binding_status="Shortcut updated";capture=false;}
            else {binding_status="Unavailable or already assigned; try another key";}
            return true;
        }
        const auto c=retro::chord(e);
        const auto matches=[&](Command cmd){return c==settings.shortcuts[static_cast<std::size_t>(cmd)];};
        // Cancel the innermost active UI first. Escape only leaves fullscreen
        // when there is no cancellable menu, dialog or pending interaction.
        if(matches(Command::cancel)||(e.key==SDLK_ESCAPE&&fullscreen_active())) {
            if(ui.dismiss_dropdown()) return true;
            if(pending_file&&modal==Modal::none) {pending_file.reset();add_log("Queued file operation cancelled.");}
            else if(bankruptcy_confirmation) answer_bankruptcy(false);
            else if(modal==Modal::none&&controller.transaction_request()) controller.close_transaction();
            else if(modal!=Modal::none||open_menu||menu_key) command(Command::cancel);
            else if(e.key==SDLK_ESCAPE&&fullscreen_active()) set_fullscreen(false);
            else command(Command::cancel);
            return true;
        }
        if(matches(Command::fullscreen)) {set_fullscreen();return true;}
        if((modal==Modal::trade_receipt||modal==Modal::purchase_warning)&&
           (matches(Command::advance)||e.key==SDLK_SPACE||e.key==SDLK_RETURN)) {
            close();return true;
        }
        if(modal==Modal::transaction && financial_mode && (e.mod&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI))==0) {
            std::optional<std::size_t> index;
            if(e.key>=SDLK_A&&e.key<=SDLK_Z) index=static_cast<std::size_t>(e.key-SDLK_A);
            else if(e.key>=SDLK_1&&e.key<=SDLK_2) index=26+static_cast<std::size_t>(e.key-SDLK_1);
            if(index) {if(*index<financial_deeds.size()) apply_financial(*index);else financial_status="No property assigned to that key";return true;}
        }
        if(modal==Modal::trade_response&&!counter_draft&&(e.mod&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI))==0) {
            if(e.key==SDLK_Y||e.key==SDLK_N) {answer_trade(e.key==SDLK_Y);return true;}
            if(e.key==SDLK_C) {start_counter();return true;}
        }
        if(matches(Command::menu)) {command(Command::menu);return true;}
        if(modal!=Modal::none) return false;
        if(open_menu) {
            auto m=*open_menu;
            if(e.key==SDLK_LEFT||e.key==SDLK_RIGHT) {
                open_menu=(m+(e.key==SDLK_LEFT?menus.size()-1:1))%menus.size();menu_row=0;ui.set_focus("menu-item0");return true;
            }
            const auto count=menus[m].items.size();
            for(std::size_t i=0;i<count;++i) if(ui.has_focus("menu-item"+std::to_string(i))) menu_row=i;
            if(e.key==SDLK_UP) menu_row=(menu_row+count-1)%count;
            else if(e.key==SDLK_DOWN) menu_row=(menu_row+1)%count;
            else if(e.key==SDLK_RETURN) {
                for(std::size_t i=0;i<menus.size();++i) if(ui.has_focus("menu"+std::to_string(i))) {
                    open_menu=i;menu_row=0;ui.set_focus("menu-item0");return true;
                }
                menu_action(m,menu_row);return true;
            } else return false;
            ui.set_focus("menu-item"+std::to_string(menu_row));
            return true;
        }
        if((e.mod&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI))==0&&(e.key==SDLK_Y||e.key==SDLK_N)) {
            if(const auto binary=binary_choice()) { (void)submit_kind(e.key==SDLK_Y?binary->yes:binary->no);return true; }
        }
        if(finance_screen()&&(e.mod&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI))==0) {
            if(bankruptcy_confirmation) {
                if(e.key==SDLK_Y||e.key==SDLK_N) {answer_bankruptcy(e.key==SDLK_Y);return true;}
            } else if(auction_screen()) {
                if(e.key==SDLK_RETURN&&ui.has_focus("bid-amount")) {place_bid(false);return true;}
                if(e.key==SDLK_B) {place_bid(true);return true;}
                if(e.key==SDLK_P) {(void)submit_kind(controller.game().auction()?D::auction_pass:D::building_pass);return true;}
            }
        }
        if(!ui.editing()&&(e.mod&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI))==0) {
            for(const auto& action:actions) {
                if(decision_shortcut(action.kind)==e.key) {
                    const auto kind=action.kind;
                    (void)submit_kind(kind);
                    return true;
                }
            }
        }
        if(!ui.editing()&&(e.mod&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI))==0) {
            const auto& game=controller.game();
            const auto financier=game.financing_player();
            const bool purchase_financing=game.phase()==TurnPhase::awaiting_landing&&financier&&
                game.player(*financier).setup.controller==ControllerKind::human;
            if(e.key==SDLK_T&&incoming_trade()&&controller.ready()&&!controller.paused()) {show_trade_response();return true;}
            if(e.key==SDLK_B||e.key==SDLK_M||e.key==SDLK_T) {
                const auto kind=e.key==SDLK_B?TransactionKind::construction:e.key==SDLK_M?TransactionKind::mortgage:TransactionKind::trade;
                if((!purchase_financing||kind==TransactionKind::mortgage)&&
                   !controller.transaction_request()&&!controller.transaction_actors(kind).empty()) {
                    transaction_request(kind);return true;
                }
            }
        }
        if(e.key==SDLK_RETURN && ui.has_focus("actions")&&!binary_choice()) {dispatch(false);return true;}
        for(std::size_t i=0;i<settings.shortcuts.size();++i) if(c==settings.shortcuts[i]) {
            command(static_cast<Command>(i));return true;
        }
        return false;
    }
    void add_log(std::string line) {
        constexpr std::size_t limit=512;
        if(game_log.size()>=limit) {game_log.erase(game_log.begin());if(log_offset>0) --log_offset;}
        game_log.push_back(std::move(line));
    }
    void flush_arrival_log() {
        if(!arrival_log) return;
        if(arrival_log->destination) {selected_space=arrival_log->destination;detail_offset=0;}
        for(auto& line:arrival_log->lines) add_log(std::move(line));
        arrival_log.reset();
    }
    void apply_pending_substitution() {
        if(!pending_substitution||!controller.ready()||controller.waiting_for_end_ack()||
            controller.open_transaction()||controller.transaction_request()||
            controller.game().phase()!=TurnPhase::awaiting_roll) return;
        const auto request=*pending_substitution;pending_substitution.reset();
        try {
            controller.substitute_controller(request.id,request.kind,request.difficulty);dirty=true;
            add_log(controller.game().player(request.id).setup.name+
                (request.kind==ControllerKind::human?": now human-controlled":": now AI-controlled"));
            actions.clear();selection=action_offset=0;ui.reset_focus();
        } catch(const std::exception& e) {add_log(std::string("Substitution not applied: ")+e.what());}
    }
    void tick(std::uint64_t elapsed) {
        if(recovery_mode) return;
        try {tick_impl(elapsed);}
        catch(const std::overflow_error& error) {recover_overflow(error);}
    }
    void tick_impl(std::uint64_t elapsed) {
        if(started&&controller.game().phase()!=TurnPhase::finished&&!controller.paused()&&
           ((modal==Modal::none&&!open_menu)||controller.game().pending_rent_decision()||controller.game().pending_rent_challenge()))
            session_elapsed+=std::min(elapsed,std::numeric_limits<std::uint64_t>::max()-session_elapsed);
        capture_history();
        if(pending_file&&modal==Modal::none&&!open_menu&&safe_file_boundary()) {
            const auto request=*pending_file;pending_file.reset();begin_file(request);
        }
        if(!running) return;
        const bool had_actions=!actions.empty();
        const auto previous_token=controller.displayed_token();
        if(go_bill) {
            go_bill->elapsed+=std::min(elapsed,salary_bill_ms-go_bill->elapsed);
            if(go_bill->elapsed==salary_bill_ms||!controller.effective_preferences().financial_animation) go_bill.reset();
        }
        if(bill) {
            bill->elapsed+=std::min<std::uint64_t>(elapsed,700-bill->elapsed);
            if(bill->elapsed==700||!controller.effective_preferences().financial_animation) bill.reset();
        }
        if(!rent_evasion_result&&((modal==Modal::none && !open_menu)||controller.game().pending_rent_challenge()||
           controller.game().pending_rent_decision())) {
            const bool result_pending=controller.game().competitive_result().has_value()&&!victory_acknowledged;
            if(result_pending&&!controller.open_transaction()) controller.close_transaction();
            if(modal==Modal::none&&!open_menu&&!result_pending) apply_pending_substitution();
            const auto time_before=controller.game().timer().elapsed_ms;
            controller.update(elapsed,pending_substitution.has_value()||pending_rule_editor||pending_advanced_editor||pending_file.has_value()||result_pending);
            if(controller.game().timer().elapsed_ms!=time_before) dirty=true;
            if(controller.open_transaction()) open_transaction_dialog();
        }
        const auto moving=controller.displayed_token();
        const auto play=[&](retro::Cue cue,bool victory=false){effects.play(cue,controller.effective_preferences(),victory);};
        // Wait for the actual Go to Jail landing frame, not the movement
        // event (which arrives as soon as the authoritative roll is resolved).
        // Instant/skipped travel and direct jail cards have no such frame.
        const auto play_jail_if_due=[&]() {
            if(!pending_jail_sound||controller.waiting_for_card_ack()) return false;
            const bool same=moving&&moving->player==*pending_jail_sound;
            if(same&&!moving->jail_landing) return false;
            if(!same&&controller.animated_dice()&&
               (!previous_token||previous_token->player!=*pending_jail_sound)) return false;
            pending_jail_sound.reset();
            play(retro::Cue::jail);
            return true;
        };
        const auto credit_go_if_due=[&](bool completed=false) {
            if(!pending_go||(!completed&&controller.pending_go_credit())) return false;
            const auto arrival=*pending_go;
            pending_go.reset();
            const auto& name=controller.game().player(arrival.credit.player).setup.name;
            const auto currency=controller.game().board().currency();
            add_log(name+": GO +"+currency+std::to_string(arrival.credit.amount));
            add_log(name+" cash: "+currency+std::to_string(arrival.cash_after));
            if(controller.effective_preferences().financial_animation)
                go_bill=SalaryBill{arrival.credit,0};
            play(retro::Cue::go);
            return true;
        };
        const bool go_impact=credit_go_if_due();
        const bool jail_impact=play_jail_if_due();
        if(!moving&&!controller.animated_dice()) flush_arrival_log();
        if(previous_token && (!moving || previous_token->location!=moving->location) &&
           !jail_impact && !go_impact && !previous_token->jail_landing) play(retro::Cue::step);
        while(const auto event=controller.take_event()) {
            // A subsequent decision means the preceding travel has finished.
            (void)credit_go_if_due(true);
            flush_arrival_log();
            // Cards are revealed when their overlay opens; a subsequent
            // card-directed journey must not delay the card's own text.
            const bool defer=!event->card&&(event->path||event->movement||event->dice)&&
                (controller.displayed_token()||controller.animated_dice());
            if(defer) arrival_log.emplace();
            const auto event_log=[&](std::string line) {
                if(defer) arrival_log->lines.push_back(std::move(line));
                else add_log(std::move(line));
            };
            dirty=true;
            if(event->dice) play(retro::Cue::dice);
            const auto go=go_credit(*event);
            if(go) {
                const auto recipient=std::find_if(event->after.players.begin(),event->after.players.end(),
                    [&](const auto& p){return p.id==go->player;});
                if(recipient!=event->after.players.end()) pending_go=GoArrival{*go,recipient->cash};
            }
            if(event->path&&event->path->jailed) {
                pending_jail_sound=event->path->player;
                (void)play_jail_if_due();
            }
            if(event->rent_payment&&controller.effective_preferences().financial_animation) bill=Bill{*event->rent_payment,0};
            if(event->action==D::purchase) play(retro::Cue::purchase);
            if(event->action==D::build||event->action==D::funded_build||event->action==D::debt_sell) play(retro::Cue::build);
            if(event->action==D::auction_minimum_bid||event->action==D::building_minimum_bid) play(retro::Cue::bid);
            if(event->action==D::auction_pass||event->action==D::auction_minimum_bid||
               event->action==D::building_pass||event->action==D::building_minimum_bid) {
                if(controller.game().phase()!=TurnPhase::awaiting_auction&&controller.game().phase()!=TurnPhase::awaiting_building_auction)
                    play(retro::Cue::gavel);
            }
            if(event->action==D::bankruptcy) play(retro::Cue::finish);
            bool received=false,paid=false;
            for(const auto& after:event->after.players) {
                const auto old=std::find_if(event->before.players.begin(),event->before.players.end(),[&](const auto& p){return p.id==after.id;});
                if(old==event->before.players.end()) continue;
                const auto cash=after.cash-(go&&go->player==after.id?go->amount:0);
                received|=cash>old->cash;paid|=cash<old->cash;
            }
            if(paid) play(retro::Cue::pay);
            if(received) play(retro::Cue::receive);
            message=event->action?action_name(*event->action):"Game clock updated";
            std::string entry=event->actor?controller.game().player(*event->actor).setup.name+": ":"";
            entry+=message;
            // Explicit feedback only for the human's own deliberate attempt.
            if(event->action==D::attempt_rent_cheat&&event->actor&&
               controller.game().player(*event->actor).setup.controller==ControllerKind::human) {
                const auto& debt=controller.game().pending_debt();
                const auto& settlement=controller.game().last_debt_settlement();
                if(debt&&debt->payer==*event->actor&&debt->cause==PaymentCause::rent)
                    rent_evasion_result=RentEvasionResult{debt->amount,true,true};
                else if(settlement&&settlement->obligation.payer==*event->actor&&
                        settlement->obligation.cause==PaymentCause::rent)
                    rent_evasion_result=RentEvasionResult{settlement->obligation.amount,settlement->paid>0,false};
                if(rent_evasion_result) {
                    const auto& result=*rent_evasion_result;
                    entry+=result.caught?" - caught, rent ":" - evaded ";
                    entry+=controller.game().board().currency()+std::to_string(result.amount);
                    if(result.caught) entry+=result.unpaid?" due":" paid";
                    ui.reset_focus();
                }
            }
            if(event->bid_amount) entry+=" "+controller.game().board().currency()+std::to_string(*event->bid_amount);
            if(event->dice) {dice=event->dice;dice_roller=event->actor;card_text.clear();entry+=" ("+std::to_string(event->dice->first)+" + "+std::to_string(event->dice->second)+")";}
            if(event->card) {
                card_text=event->card->deck==DeckKind::chance?"Chance: ":"Community Chest: ";
                if(event->card->card) {
                    card_text+=event->card->card->description;
                    if(controller.waiting_for_card_ack()&&event->actor) {
                        card_view=CardView{event->card->deck,controller.game().player(*event->actor).setup.name,event->card->card->description};
                        card_offset=0;ui.reset_focus();
                    }
                }
                else card_text+=event->card->status==CardDrawStatus::chain_limit?"Card chain limit reached":"No available card";
                entry+=" - "+card_text;
                if(event->actor) {
                    selected_space=controller.game().player(*event->actor).location;detail_offset=0;
                }
            }
            if(event->movement) {
                if(defer) arrival_log->destination=event->movement->position;
                else {selected_space=event->movement->position;detail_offset=0;}
                entry+=" -> "+controller.game().board().by_id(event->movement->position).name;
            }
            if(event->ai_trade_completed) {
                 const auto& preview=*event->ai_trade_completed;
                 const auto& terms=preview.terms;
                 const auto& game=controller.game();
                 const auto summarize=[&](const TradeBundle& bundle) {
                     std::string result;
                     const auto append=[&](std::string value){if(!result.empty()) result+=", ";result+=value;};
                     for(auto id:bundle.deeds) append(game.board().by_id(id).name);
                     for(const auto& card:bundle.jail_cards) append(card_label(card));
                     if(bundle.cash>0) append(game.board().currency()+std::to_string(bundle.cash)+" cash");
                     return result.empty()?std::string("nothing"):result;
                 };
                 event_log("Trade completed: "+game.player(terms.proposer).setup.name+" gives "+summarize(terms.offered));
                 event_log(game.player(terms.recipient).setup.name+" gives "+summarize(terms.requested));
                 const bool human_observer=std::any_of(game.players().begin(),game.players().end(),
                     [](const auto& p){return p.setup.controller==ControllerKind::human;});
                 if(human_observer&&!controller.fast_mode()&&modal==Modal::none) {
                     reset_trade_draft();
                     trade_receipt=TradeReceipt{preview,event->before.properties};
                     show(Modal::trade_receipt);
                     ui.set_focus("trade-receipt-continue");
                 }
             }
             if(event->trade_reason&&event->actor) {
                const auto& player=controller.game().player(*event->actor);
                const bool terse=player.personality&&player.personality->difficulty==AiDifficulty::hard;
                std::string reason;
                switch(*event->trade_reason) {
                case TradeReason::acceptable:reason=terse?"Acceptable terms.":"That works for me.";break;
                case TradeReason::completes_group:reason=terse?"Completes my group.":"This gives me a complete group.";break;
                case TradeReason::funds_debt:reason=terse?"Covers my debt.":"I need the cash to settle my debt.";break;
                case TradeReason::development_capital:reason=terse?"I need building capital.":"I need to keep enough cash to build.";break;
                case TradeReason::unacceptable:reason=terse?"Terms insufficient.":"Those terms don't work for me.";break;
                case TradeReason::unavailable:reason="I cannot agree to this offer.";break;
                }
                entry+=" - "+reason;
                if(controller.game().pending_trade()) {
                    explained_trade=controller.game().pending_trade()->id;
                    trade_explanation=player.setup.name+": "+reason;
                }
            }
            if(event->actor&&(event->action==D::purchase||event->action==D::auction_minimum_bid)) {
                for(const auto& property:event->after.properties) {
                    if(property.owner!=event->actor||!property.mortgaged) continue;
                    const auto old=std::find_if(event->before.properties.begin(),event->before.properties.end(),
                        [&](const auto& p){return p.space==property.space;});
                    if(old!=event->before.properties.end()&&!old->mortgaged)
                        event_log(controller.game().player(*event->actor).setup.name+": Mortgage "+
                            controller.game().board().by_id(property.space).name);
                }
            }
            if(event->tax_payment) {
                const auto& tax=*event->tax_payment;
                const auto currency=controller.game().board().currency();
                const auto amount=currency+std::to_string(tax.paid)+" paid"+
                    (tax.written_off?" ("+currency+std::to_string(tax.written_off)+" unpaid)":"");
                if(event->action==D::tax_flat||event->action==D::tax_percentage||event->action==D::resolve_tax)
                    entry+=" - "+amount;
                else {
                    const auto name=tax.obligation.cause==PaymentCause::income_tax?"Income tax: ":"Luxury tax: ";
                    event_log(controller.game().player(tax.obligation.payer).setup.name+": "+name+amount);
                }
            }
            if(!defer&&event->movement&&!event->card) (void)credit_go_if_due();
            event_log(std::move(entry));
            for(const auto& after:event->after.players) {
                const auto before=std::find_if(event->before.players.begin(),event->before.players.end(),
                    [&](const auto& p){return p.id==after.id;});
                const auto cash=after.cash-(go&&go->player==after.id?go->amount:0);
                if(before!=event->before.players.end() && before->cash!=cash)
                    event_log(after.name+" cash: "+controller.game().board().currency()+std::to_string(cash));
                if(before!=event->before.players.end()&&before->active&&!after.active) event_log(after.name+" eliminated");
            }
            (void)credit_go_if_due();
            if(event->action==D::bankruptcy&&controller.game().last_bankruptcy()) {
                const auto& result=*controller.game().last_bankruptcy();
                const auto& currency=controller.game().board().currency();
                event_log("Bankruptcy: "+currency+std::to_string(result.cash_to_creditor)+" paid; "+currency+std::to_string(result.written_off)+" unpaid");
            }
            if(event->action==D::bankruptcy||event->action==D::auction_minimum_bid||event->action==D::auction_pass) {
                for(const auto& property:event->after.properties) {
                    const auto old=std::find_if(event->before.properties.begin(),event->before.properties.end(),[&](const auto& p){return p.space==property.space;});
                    if(old!=event->before.properties.end()&&old->owner!=property.owner)
                        event_log(controller.game().board().by_id(property.space).name+" -> "+(property.owner?controller.game().player(*property.owner).setup.name:"Bank"));
                }
            }
            selection=action_offset=0;
        }
        capture_history();
        if(pending_file&&modal==Modal::none&&!open_menu&&safe_file_boundary()) {
            const auto request=*pending_file;pending_file.reset();begin_file(request);
        }
        if(!running) return;
        maybe_autosave();
        const auto& game=controller.game();
        if(!victory_acknowledged&&game.competitive_result()&&controller.ready()&&!controller.waiting_for_end_ack()&&
           !controller.open_transaction()&&!controller.transaction_request()&&modal==Modal::none&&!open_menu&&!rent_evasion_result&&
           (game.phase()==TurnPhase::finished||(game.solo_playing()&&game.phase()==TurnPhase::awaiting_roll))) {
            play(retro::Cue::finish,true);show(Modal::victory);
        }
        if(pending_rule_editor&&game.phase()==TurnPhase::finished) {
            pending_rule_editor=false;
            add_log("Rule editing request cancelled: game ended.");
        }
        if(pending_rule_editor&&modal==Modal::none&&!open_menu&&!rent_evasion_result&&
           (!game.competitive_result()||victory_acknowledged)&&controller.can_edit_rules())
            open_rule_editor();
        if(pending_advanced_editor&&game.phase()==TurnPhase::finished) {
            pending_advanced_editor=false;add_log("Advanced editing request cancelled: game ended.");
        }
        if(pending_advanced_editor&&modal==Modal::none&&!open_menu&&!rent_evasion_result&&
           (!game.competitive_result()||victory_acknowledged)&&controller.can_edit_rules())
            open_advanced_editor();
        refresh_bid();
        if(!debt_screen()) bankruptcy_confirmation.reset();
        if(modal==Modal::transaction&&!controller.open_transaction()) close();
        actions=rent_evasion_result?std::vector<DecisionAction>{}:controller.human_actions();
        if(transaction_boundary(controller.game().phase()))
            std::erase_if(actions,[](const auto& a){return a.kind==D::build||a.kind==D::funded_build||a.kind==D::redeem;});
        if(selection>=actions.size()) selection=0;
        if(!rent_evasion_result&&modal==Modal::none&&!open_menu&&incoming_trade()&&
           controller.ready()&&!controller.paused()&&shown_trade!=controller.game().pending_trade()->id)
            show_trade_response();
        if(!had_actions&&!actions.empty()&&modal==Modal::none&&!open_menu)
            ui.set_focus(binary_choice()?"decision-no":actions.size()==1?"confirm":"actions");
    }
    // Bound the work per frame; process display events and real-time clocks
    // only once per frame, while preserving every individual engine action.
    void fast_batch() {
        if(!controller.fast_mode()) return;
        const auto deadline=SDL_GetTicks()+8;
        for(unsigned i=0;i<32&&SDL_GetTicks()<deadline;++i) {
            if(modal!=Modal::none||open_menu||rent_evasion_result||controller.paused()||
               controller.pause_pending()||controller.waiting_for_card_ack()||controller.waiting_for_end_ack()||
               controller.open_transaction()||controller.game().pending_rent_challenge()||
               controller.game().pending_rent_decision()) break;
            const auto context=decision_context(controller.game());
            if(!context||controller.game().player(context->actor).setup.controller==ControllerKind::human) break;
            tick(0);
        }
    }
    [[nodiscard]] std::optional<SDL_Color> dice_edge() const {
        const auto& game=controller.game();
        std::optional<PlayerId> actor;
        if(controller.animated_dice()&&dice_roller) actor=dice_roller;
        else if(const auto moving=controller.displayed_token()) actor=moving->player;
        else if(controller.end_ack_actor()) actor=controller.end_ack_actor();
        else if(game.phase()!=TurnPhase::finished) actor=game.current_player()?game.current_player():game.next_order_player();
        if(!actor) return {};
        const auto& players=game.players();
        const auto it=std::find_if(players.begin(),players.end(),[&](const auto& p){return p.id==*actor;});
        if(it==players.end()) return {};
        return retro::player_color(static_cast<std::size_t>(it-players.begin()),appearance);
    }
    void draw_main() {
        const auto layout=retro::board_layout(canvas);
        ui.set_palette(retro::PaletteMode::light_center);
        const auto& colors=ui.colors();
        ui.fill(layout.interior,colors.surface);
        const auto& game=controller.game();
        const auto r=layout.center;
        const float x=r.x+4,y=r.y+4,width=r.w-8;
        ui.outline(r);ui.text(x,y,game.solo_playing()?"SOLO PLAY":"TURN",colors.accent);
        if(controller.fast_mode()) retro::fit_text(ui,{x+76,y,width-76,10},"FAST",colors.accent,true);
        const float die=std::min({54.0F,width*0.39F,r.h*0.15F});
        const float gap=8;
        const float dice_left=x+(width-2*die-gap)/2;
        const auto shown=controller.animated_dice()?controller.animated_dice():dice;
        const auto edge=dice_edge();
        retro::draw_die(ui,{dice_left,y+14,die,die},shown?shown->first:0,edge);
        retro::draw_die(ui,{dice_left+die+gap,y+14,die,die},shown?shown->second:0,edge);
        retro::fit_text(ui,{x,y+16+die,width,13},
            std::to_string(game.completed_moves())+" moves",colors.muted,true);
        const auto context=decision_context(game);
        std::string current=controller.animated_dice()?"Rolling dice...":controller.displayed_token()?"Moving...":controller.end_ack_actor()?
            "Turn complete: "+game.player(*controller.end_ack_actor()).setup.name:game.phase()==TurnPhase::finished?"Game finished":
            game.phase()==TurnPhase::awaiting_rent_challenge&&game.current_player()?"Decision: "+game.player(*game.current_player()).setup.name:
            context?"Decision: "+game.player(context->actor).setup.name:"Waiting...";
        if(game.phase()==TurnPhase::awaiting_speed_choice) current="Speed Die: choose destination";
        if(game.phase()==TurnPhase::awaiting_debt && game.pending_debt())
            current="Amount due: "+game.board().currency()+std::to_string(game.pending_debt()->amount);
        if(controller.pause_pending()) current="Pause pending - waiting for current action to complete.";
        if(recovery_mode) current="Numeric limit - paused";
        if(pending_file) current="File operation queued";
        const float action_y=y+die+48;
        retro::fit_text(ui,{x,y+die+30,width,16},current,colors.ink);
        std::vector<std::string> labels;
        for(const auto& a:actions) {
            std::string label=action_name(a.kind);
            if(a.kind==D::continue_turn) label="End turn";
            if(a.kind==D::roll_movement && game.player(context->actor).jailed) label="Roll doubles";
            if(a.kind==D::pay_jail_fine) label="Pay fine "+game.board().currency()+std::to_string(game.rules().jail_fine);
            if(a.kind==D::tax_flat) label="Pay "+game.board().currency()+std::to_string(effective_tax_rules(game.rules(),game.board().taxes()).income_flat);
            if(a.kind==D::tax_percentage) label="Pay "+std::to_string(effective_tax_rules(game.rules(),game.board().taxes()).income_percent)+"% tax";
            if(a.space) label+=" "+game.board().by_id(*a.space).name;
            if(a.amount) label+=" "+game.board().currency()+std::to_string(*a.amount);
            if(const auto shortcut=decision_shortcut(a.kind)) label="["+std::string(SDL_GetKeyName(*shortcut))+"] "+label;
            labels.push_back(std::move(label));
        }
        const float action_height=std::clamp(r.h*0.20F,40.0F,112.0F);
        const SDL_FRect area{x,action_y,width,action_height};
        const float buttons_y=action_y+3+action_height;
        const float half=(width-3)/2;
        const auto binary=binary_choice();
        if(binary) {
            // Keep both buttons explicit; the generic advancement key is never a vote.
            ui.fill(area,colors.control);ui.outline(area);
            retro::fit_text(ui,{x+4,action_y+4,width-8,action_height-8},binary->question,colors.ink);
            const auto choose=*binary;
            const bool yes=std::any_of(actions.begin(),actions.end(),[&](const auto& a){return a.kind==choose.yes;});
            if(ui.button("decision-yes",{x,buttons_y,half,22},choose.yes_label,yes||(choose.yes==D::purchase&&purchase_short_of_cash()))) (void)submit_kind(choose.yes);
            if(ui.button("decision-no",{x+half+3,buttons_y,half,22},choose.no_label)) (void)submit_kind(choose.no);
        } else if(controller.waiting_for_end_ack()||labels.size()==1) {
            const std::string label=controller.waiting_for_end_ack()?"End turn":labels.front();
            ui.fill(area,colors.control);ui.outline(area);
            retro::fit_text(ui,{x+4,action_y+4,width-8,action_height-8},card_text.empty()?label:card_text,colors.ink);
            if(ui.button("confirm",{x,buttons_y,width,22},label,!controller.paused())) {
                if(controller.waiting_for_end_ack()) dispatch(true);else dispatch(false);
            }
        } else {
            bool activated=false;
            if(labels.empty()) {
                std::string status=card_text.empty()?message:card_text;
                if(controller.paused()) status="Paused";
                retro::fit_text(ui,area,status,colors.muted);
            } else (void)ui.list("actions",area,labels,selection,action_offset,&activated);
            if(activated) dispatch(false);
            if(ui.button("confirm",{x,buttons_y,half,22},"OK",!actions.empty(),"Confirm selected action")) dispatch(false);
            if(ui.button("advance",{x+half+3,buttons_y,half,22},"Next",!actions.empty()||!controller.ready(),"Safe ordinary progress (Space by default)")) dispatch(true);
        }
        if(ui.button("pause",{x,buttons_y+25,width,20},controller.paused()?"Resume":controller.pause_pending()?"Pause pending":"Pause")) toggle_pause();
        const float tx_y=buttons_y+48;
        const float third=(width-6)/3;
        const auto financier=game.financing_player();
        const bool financing=game.phase()==TurnPhase::awaiting_landing && financier &&
            game.player(*financier).setup.controller==ControllerKind::human;
        if(controller.transaction_request()&&!controller.open_transaction()&&!financing) {
            if(ui.button("cancel-transaction",{x,tx_y,width,20},"Cancel pending transaction")) controller.close_transaction();
        } else {
            const auto financial_button=[&](std::string_view id,SDL_FRect rect,std::string_view first,std::string_view second,TransactionKind kind,bool enabled) {
                const auto help=std::string(first)+(second.empty()?"":" "+std::string(second));
                if(ui.button(id,rect,"",enabled,help)) transaction_request(kind);
                const auto color=enabled?colors.ink:colors.muted;
                if(second.empty()) retro::fit_text(ui,{rect.x+2,rect.y+1,rect.w-4,rect.h-2},first,color,true);
                else {
                    retro::fit_text(ui,{rect.x+2,rect.y,rect.w-4,rect.h/2},first,color,true);
                    retro::fit_text(ui,{rect.x+2,rect.y+rect.h/2,rect.w-4,rect.h/2},second,color,true);
                }
            };
            financial_button("build-window",{x,tx_y,third,20},"(B)uy/Sell","Houses",TransactionKind::construction,!financing);
            financial_button("mortgage-window",{x+third+3,tx_y,third,20},"(M)ortgage/","Unmortgage",TransactionKind::mortgage,true);
            if(incoming_trade()) {
                if(ui.button("trade-review-main",{x+2*(third+3),tx_y,third,20},"Review (T)",controller.ready()&&!controller.paused())) show_trade_response();
            } else financial_button("trade-window",{x+2*(third+3),tx_y,third,20},"(T)rade","",TransactionKind::trade,!financing);
        }
        const float header=tx_y+25;
        ui.text(x,header,"GAME LOG",colors.accent);
        const SDL_FRect log{x,header+12,width,std::max(17.0F,r.y+r.h-header-16)};
        const auto lines=retro::wrap_lines(game_log,log.w);
        const auto rows=static_cast<std::size_t>(std::max(1.0F,std::floor((log.h-4)/14)));
        if(log_follow) log_offset=lines.size()>rows?lines.size()-rows:0;
        ui.scroll_panel("game-log",log,lines,log_offset);
        log_follow=log_offset+rows>=lines.size();

        if(!selected_space) selected_space=game.board().at_position(0).id;
        ui.set_palette(retro::PaletteMode::dark);
        if(const auto selected=retro::draw_board(ui,layout,game,selected_space,controller.displayed_token(),appearance)) {
            selected_space=selected;detail_offset=0;
        }
        ui.set_palette(retro::PaletteMode::light_center);
        if(const auto player=retro::draw_players(ui,layout.players,game,appearance,controller.pending_go_credit(),
            go_bill&&controller.effective_preferences().financial_animation?std::optional{go_bill->credit}:std::nullopt)) {
            portfolio_player=player;portfolio_offset=0;show(Modal::portfolio);
        }
        if(bill&&controller.effective_preferences().financial_animation) {
            const auto& players=game.players();
            const auto position=[&](PlayerId id) {
                const auto it=std::find_if(players.begin(),players.end(),[&](const auto& p){return p.id==id;});
                return static_cast<float>(std::distance(players.begin(),it));
            };
            const auto panel=layout.players;
            const float row=std::min(57.0F,(panel.h-45)/static_cast<float>(players.size()));
            const float t=static_cast<float>(bill->elapsed)/700.0F;
            const float from=panel.y+18+(position(bill->payment.payer)+0.5F)*row;
            const float to=panel.y+18+(position(bill->payment.recipient)+0.5F)*row;
            const float bill_y=from+(to-from)*t-9;
            const bool alongside_go=go_bill&&std::abs(bill_y+9-(panel.y+18+(position(go_bill->credit.player)+0.5F)*row))<20;
            const float width_bill=std::min(66.0F,alongside_go?(panel.w-12)*0.43F:panel.w-12);
            const SDL_FRect note{alongside_go?panel.x+6:panel.x+panel.w-width_bill-6,bill_y,width_bill,18};
            ui.fill(note,{196,224,176,255});ui.outline(note,{32,104,54,255});
            retro::fit_text(ui,note,game.board().currency()+std::to_string(bill->payment.amount),{26,70,36,255},true);
        }
        const auto d=layout.detail;
        ui.outline(d);ui.text(d.x+5,d.y+5,"PROPERTY",colors.accent);
        const auto& info=game.board().by_id(*selected_space);
        if(info.deed) ui.fill({d.x+4,d.y+17,d.w-8,5},retro::group_color(info.deed->group));
        const SDL_FRect details{d.x+3,d.y+25,d.w-6,d.h-28};
        ui.scroll_panel("deed-info",details,retro::wrap_lines(retro::deed_details(game,*selected_space),details.w),detail_offset);
        ui.set_palette(retro::PaletteMode::dark);
        const float footer=static_cast<float>(canvas.height)-13;
        ui.text(8,footer,"Alt: menu   Space: advance   Click property/player to inspect",retro::muted,
            (canvas.width-16)/8);
    }
    void draw_menu() {
        const bool shown=settings.pinned_menu||top_hover||menu_key||open_menu.has_value();
        if(!shown||modal!=Modal::none) return;
        const float w=static_cast<float>(canvas.width);
        ui.fill({0,0,w,30},retro::panel);
        float x=5;
        std::array<float,menus.size()> starts{};
        for(std::size_t i=0;i<menus.size();++i) {
            starts[i]=x;
            const auto width=static_cast<float>(menus[i].label.size()*8+22);
            if(ui.button("menu"+std::to_string(i),{x,2,width,25},menus[i].label)) {
                if(open_menu==i) {open_menu.reset();menu_key=false;}
                else {open_menu=i;menu_row=0;ui.set_focus("menu-item0");}
            }
            x+=width+2;
        }
        if(!open_menu) return;
        const auto m=*open_menu;
        const auto& items=menus[m].items;
        const float width=300;
        const float left=std::min(starts[m],w-width-4);
        ui.fill({left,30,width,static_cast<float>(items.size())*27+4},retro::background);
        ui.outline({left,30,width,static_cast<float>(items.size())*27+4},retro::accent);
        for(std::size_t row=0;row<items.size();++row) {
            const auto& item=items[row];
            std::string label=ui.has_focus("menu-item"+std::to_string(row))?"> ":"  ";
            label+=item.label;
            if(m==1&&row==4&&pending_rule_editor) label="Cancel queued rule editing";
            if(m==1&&row==3&&pending_advanced_editor) label="Cancel queued advanced editing";
            if(item.command==Command::fast_mode) label+=controller.fast_mode()?" [ON]":" [OFF]";
            if(m==5&&row==6) label+=settings.autosave?" [ON]":" [OFF]";
            if(!item.later.empty()) label+=" ["+std::string(item.later)+"]";
            if(ui.button("menu-item"+std::to_string(row),{left+2,32+static_cast<float>(row)*27,width-4,26},
                label,(!(m==0&&row==6)|| (controller.game().solo_playing()&&controller.ready()&&controller.game().can_continue_solo()))&&(!(m==0&&row==9)||can_resign()),item.later.empty()?"":"Available in a later checkpoint")) {menu_action(m,row);break;}
        }
    }
    static Money trade_cash(const std::string& value) {
        if(value.empty()) return 0;
        Money amount{};
        const auto result=std::from_chars(value.data(),value.data()+value.size(),amount);
        if(result.ec!=std::errc{}||result.ptr!=value.data()+value.size()||amount<0)
            throw std::logic_error("Enter a nonnegative whole cash amount");
        return amount;
    }
    static std::string card_label(const JailReleaseCard& card) {
        return std::string(card.deck==DeckKind::chance?"Chance":"Chest")+" jail card #"+std::to_string(card.card_id);
    }
    void draw_finance_screen() {
        const auto& game=controller.game();
        const auto ctx=decision_context(game);
        if(!ctx) return;
        const TradeLayout l(canvas);
        const float x=l.x,y=l.y,w=l.width,half=l.half,right=l.right,footer=l.footer;
        ui.set_palette(retro::PaletteMode::light_center);
        const auto& c=ui.colors();
        const auto money=[&](Money amount){return game.board().currency()+std::to_string(amount);};
        const auto line=[&](float xx,float yy,float width,std::string_view text,bool heading=false) {
            retro::fit_text(ui,{xx,yy,width,18},text,heading?c.accent:c.ink);
        };
        const auto button=[&](std::string_view id,SDL_FRect r,std::string_view text,bool enabled=true) {
            const bool hit=ui.button(id,r,"",enabled,text);
            retro::fit_text(ui,{r.x+3,r.y+2,r.w-6,r.h-4},text,enabled?c.ink:c.muted,true);
            return hit;
        };
        const bool human=game.player(ctx->actor).setup.controller==ControllerKind::human;
        const bool ready=human&&controller.ready()&&!controller.paused();
        const auto has=[&](D kind){return std::any_of(actions.begin(),actions.end(),[&](const auto& a){return a.kind==kind;});};
        const auto tx=[&](std::string_view id,SDL_FRect r,std::string_view label,TransactionKind kind) {
            if(button(id,r,label,ready&&!controller.transaction_actors(kind).empty())) transaction_request(kind);
        };
        if(auction_screen()) {
            refresh_bid();
            const bool property=game.auction().has_value();
            ui.dialog(l.rect,property?"PROPERTY AUCTION":"BUILDING AUCTION");
            const auto actor=ctx->actor;
            const auto target=property?game.auction()->space:std::find_if(game.building_auction()->remaining.begin(),game.building_auction()->remaining.end(),[&](const auto& d){return d.player==actor;})->space;
            line(x,y,w,game.board().by_id(target).name,true);
            PlayerId leader{};
            bool has_leader=false;
            if(property) {
                if(const auto& current=game.auction()->leader;current) {leader=*current;has_leader=true;}
            } else if(const auto& current=game.building_auction()->leader;current) {
                leader=current->player;has_leader=true;
            }
            const auto high=property?game.auction()->high_bid:game.building_auction()->high_bid;
            line(x,y+20,half,has_leader?"High bid: "+money(high):"No bids yet");
            line(right,y+20,half,has_leader?"Leader: "+game.player(leader).setup.name:"Leader: none");
            line(x,y+40,half,"Bidder: "+game.player(actor).setup.name,true);
            line(right,y+40,half,"Cash: "+money(game.player(actor).cash));
            line(x,y+60,w,bid_minimum?"Minimum legal bid: "+money(*bid_minimum):"No higher bid possible");
            std::vector<std::string> participants;
            if(property) for(auto id:game.auction()->remaining) participants.push_back(game.player(id).setup.name+(has_leader&&leader==id?" (leading)":""));
            else for(const auto& d:game.building_auction()->remaining) participants.push_back(game.player(d.player).setup.name+" - "+game.board().by_id(d.space).name);
            std::string active="Still bidding: ";
            for(std::size_t i=0;i<participants.size();++i) {if(i) active+=", ";active+=participants[i];}
            retro::fit_text(ui,{x,y+80,w,35},active,c.ink);
            const float input_y=y+118,third=(w-8)/3;
            if(ready&&bid_minimum) {
                (void)ui.entry("bid-amount",{x,input_y,half,24},bid_text,19);
                if(button("bid-custom",{right,input_y,half,24},"Place bid")) {place_bid(false);return;}
            } else line(x,input_y,w,controller.paused()?"Paused":human?"Waiting for next decision...":"Computer considering bid...");
            if(button("bid-min",{x,input_y+28,third,22},"Min bid (B)",ready&&has(property?D::auction_minimum_bid:D::building_minimum_bid))) {place_bid(true);return;}
            if(button("bid-pass",{x+third+4,input_y+28,third,22},"Withdraw (P)",ready)) {(void)submit_kind(property?D::auction_pass:D::building_pass);return;}
            if(button("bid-pause",{x+2*(third+4),input_y+28,third,22},controller.paused()?"Resume":controller.pause_pending()?"Cancel pause":"Pause")) toggle_pause();
            if(property) {
                tx("auction-mortgage",{x,footer-25,third,21},"Mortgage",TransactionKind::mortgage);
                tx("auction-sell",{x+third+4,footer-25,third,21},"Sell buildings",TransactionKind::construction);
                tx("auction-trade",{x+2*(third+4),footer-25,third,21},"Trade",TransactionKind::trade);
            }
            retro::fit_text(ui,{x,footer,w,22},finance_message.empty()?message:finance_message,c.ink);
            return;
        }
        if(!game.pending_debt()) return;
        const auto& debt=*game.pending_debt();
        const auto cash=game.player(debt.payer).cash;
        const auto creditor=debt.recipient?game.player(*debt.recipient).setup.name:"Bank";
        ui.dialog(l.rect,bankruptcy_confirmation?"CONFIRM BANKRUPTCY":"DEBT RESOLUTION");
        if(bankruptcy_confirmation) {
            const auto& p=*bankruptcy_confirmation;
            line(x,y,w,game.player(debt.payer).setup.name+" will be eliminated.",true);
            line(x,y+20,w,"Cash to "+creditor+": "+money(p.cash_to_creditor)+"; unpaid: "+money(p.written_off));
            std::vector<std::string> lines{"Assets transferred: "+std::to_string(p.deeds.size())+" deeds, "+std::to_string(p.jail_cards.size())+" jail cards",
                "Building refunds: "+money(p.liquidation.refund_paid)};
            for(auto id:p.deeds) lines.push_back(game.board().by_id(id).name);
            ui.scroll_panel("bankruptcy-assets",{x,y+44,w,footer-y-72},retro::wrap_lines(lines,w),bankruptcy_offset);
            line(x,footer-23,w,"This cannot be undone.");
            if(button("bankruptcy-yes",{x,footer,half,24},"Declare bankruptcy (Y)")) {answer_bankruptcy(true);return;}
            if(button("bankruptcy-no",{right,footer,half,24},"Cancel (N)")) answer_bankruptcy(false);
            return;
        }
        line(x,y,w,"Debtor: "+game.player(debt.payer).setup.name,true);
        line(x,y+23,w,"Creditor: "+creditor);
        line(x,y+46,half,"Amount owed: "+money(debt.amount));
        line(right,y+46,half,"Available cash: "+money(cash));
        line(x,y+69,w,"Shortfall: "+money(std::max<Money>(0,debt.amount-cash)),true);
        line(x,y+93,w,cash>=debt.amount?"Debt funded; settling automatically.":controller.paused()?"Paused":human?"Raise funds to settle the debt.":"Computer resolving debt...");
        const float third=(w-8)/3;
        tx("debt-mortgage",{x,y+118,third,24},"Mortgage",TransactionKind::mortgage);
        tx("debt-sell",{x+third+4,y+118,third,24},"Sell buildings",TransactionKind::construction);
        tx("debt-trade",{x+2*(third+4),y+118,third,24},"Trade",TransactionKind::trade);
        if(button("debt-liquidate",{x,y+146,half,24},"Sell all buildings",ready&&has(D::debt_liquidate))) {(void)submit_kind(D::debt_liquidate);return;}
        if(button("debt-bankruptcy",{right,y+146,half,24},"Declare bankruptcy",ready&&has(D::bankruptcy))) ask_bankruptcy();
        if(button("debt-pause",{x,footer,half,24},controller.paused()?"Resume":controller.pause_pending()?"Cancel pause":"Pause")) toggle_pause();
        retro::fit_text(ui,{right,footer,half,24},finance_message.empty()?message:finance_message,c.ink);
    }
    void draw_trade() {
        const auto& game=controller.game();
        const bool response=modal==Modal::trade_response;
        const bool receipt=modal==Modal::trade_receipt;
        if(receipt&&!trade_receipt) {close();return;}
        if(response&&(!incoming_trade()||shown_trade!=game.pending_trade()->id)) {close();return;}
        const TradeLayout layout(canvas);
        const auto r=layout.rect;
        const float x=layout.x,y=layout.y,width=layout.width,half=layout.half,right=layout.right,footer=layout.footer;
        const bool read_only=response&&!counter_draft;
        ui.set_palette(retro::PaletteMode::light_center);
        const auto& colors=ui.colors();
        const auto button=[&](std::string_view id,SDL_FRect box,std::string_view label,bool enabled=true) {
            const bool pressed=ui.button(id,box,"",enabled,label);
            retro::fit_text(ui,{box.x+4,box.y+2,box.w-8,box.h-4},label,enabled?colors.ink:colors.muted,true);
            return pressed;
        };
        // Keep text high contrast; the swatch matches the board ownership and dice colors.
        const auto side_heading=[&](float left,float top,PlayerId id) {
            const auto& players=game.players();
            const auto it=std::find_if(players.begin(),players.end(),[&](const auto& p){return p.id==id;});
            const auto seat=static_cast<std::size_t>(std::distance(players.begin(),it));
            const SDL_FRect swatch{left+1,top+2,14,12};
            ui.fill(swatch,retro::player_color(seat,appearance));ui.outline(swatch,colors.ink);
            retro::fit_text(ui,{left+20,top,half-20,16},game.player(id).setup.name+" gives",colors.ink);
        };
        ui.dialog(r,receipt?"Trade completed":read_only?"Incoming trade - round "+std::to_string(game.pending_trade()->round):
            counter_draft?"Counteroffer - edit the existing terms":"Trade editor");
        if(!response&&!receipt) {
            const auto actors=controller.transaction_actors(TransactionKind::trade);
            if(actors.empty()) {close();return;}
            transaction_actor=std::min(transaction_actor,actors.size()-1);
            std::vector<std::string> names;
            for(const auto actor:actors) names.push_back(game.player(actor).setup.name);
            const auto select_seat=[&](std::string_view id,SDL_FRect rect,const std::vector<std::string>& choices,std::size_t& index) {
                if(choices.size()>1) return ui.cycle(id,rect,choices,index);
                ui.fill(rect,colors.control);ui.outline(rect);
                retro::fit_text(ui,{rect.x+7,rect.y+2,rect.w-14,rect.h-4},choices.front(),colors.ink);
                return false;
            };
            if(select_seat("trade-actor",{x,y,half,20},names,transaction_actor)) reset_trade_draft();
            const auto actor=actors[transaction_actor];
            std::vector<PlayerId> peers;std::vector<std::string> peer_names;
            for(const auto& p:game.players()) if(game.trade_window(actor,p.id)) {peers.push_back(p.id);peer_names.push_back(p.setup.name);}
            if(peers.empty()) {close();return;}
            trade_peer=std::min(trade_peer,peers.size()-1);
            if(select_seat("trade-peer",{right,y,half,20},peer_names,trade_peer)) {
                const auto selected_peer=trade_peer;reset_trade_draft();trade_peer=selected_peer;
            }
            if(trade_draft.proposer!=actor||trade_draft.recipient!=peers[trade_peer]) {
                trade_draft={actor,peers[trade_peer],{},{},{}};
                trade_preview.reset();
            }
        }
        const TradePreview* preview=receipt?&trade_receipt->preview:read_only?&game.pending_trade()->preview:
            trade_preview?&*trade_preview:nullptr;
        if(preview) {
            const auto& terms=preview->terms;
            const auto money=[&](Money value){return game.board().currency()+std::to_string(value);};
            const auto offer_lines=[&](const TradeBundle& bundle) {
                std::vector<std::string> lines;
                for(const auto id:bundle.deeds) {
                    auto name=game.board().by_id(id).name;
                    const auto mortgaged=[&] {
                        if(!receipt) return game.property(id).mortgage_principal.has_value();
                        const auto& before=trade_receipt->before;
                        const auto it=std::find_if(before.begin(),before.end(),[&](const auto& p){return p.space==id;});
                        return it!=before.end()&&it->mortgaged;
                    };
                    if(mortgaged()) name+=" [M]";
                    lines.push_back(std::move(name));
                }
                for(const auto& card:bundle.jail_cards) lines.push_back(card_label(card));
                if(bundle.cash>0) lines.push_back(money(bundle.cash)+" cash");
                if(lines.empty()) lines.emplace_back("Nothing");
                return retro::wrap_lines(lines,half);
            };
            const auto finance_lines=[&](const TradeAccount& account) {
                std::vector<std::string> lines{"Cash before: "+money(account.cash_before),
                    "Cash after: "+money(account.cash_after),
                    "Transfer fees: "+money(account.mortgage_fees),"Building refunds: "+money(account.development_refund)};
                for(const auto& mortgage:preview->mortgages) if(mortgage.recipient==account.player) {
                    lines.emplace_back("");
                    lines.push_back(game.board().by_id(mortgage.space).name);
                    lines.push_back((mortgage.redeemed?"Redeem: ":"Retain: ")+money(mortgage.payable_now)+" due now");
                    if(!mortgage.redeemed) lines.push_back("Principal: "+money(mortgage.principal)+"; interest: "+money(mortgage.locked_interest));
                }
                for(const auto& change:preview->development) {
                    auto owner=game.property(change.space).owner;
                    if(receipt) {
                        const auto& before=trade_receipt->before;
                        const auto it=std::find_if(before.begin(),before.end(),[&](const auto& p){return p.space==change.space;});
                        if(it!=before.end()) owner=it->owner;
                    }
                    const auto& receives=account.player==terms.proposer?terms.requested.deeds:terms.offered.deeds;
                    const auto& gives=account.player==terms.proposer?terms.offered.deeds:terms.requested.deeds;
                    if(std::find(receives.begin(),receives.end(),change.space)==receives.end()&&
                        (owner!=account.player||std::find(gives.begin(),gives.end(),change.space)!=gives.end())) continue;
                    lines.push_back(game.board().by_id(change.space).name+" improvements: "+
                        std::to_string(change.before.size())+" -> "+std::to_string(change.after.size()));
                }
                return lines;
            };
            const float top=(response||receipt)?y:y+24;
            side_heading(x,top,terms.proposer);
            side_heading(right,top,terms.recipient);
            const auto offered=offer_lines(terms.offered),requested=offer_lines(terms.requested);
            // Keep the exchange together at the top; long bundles and costs
            // each have their own scroll region without displacing the other.
            const float available=footer-top-64;
            const float offer_height=std::clamp(8+14*static_cast<float>(std::max(offered.size(),requested.size())),
                46.0F,available*0.55F);
            ui.scroll_panel("trade-review-offer",{x,top+18,half,offer_height},offered,trade_review_left);
            ui.scroll_panel("trade-review-request",{right,top+18,half,offer_height},requested,trade_review_right);
            const float finance_top=top+18+offer_height+4;
            retro::fit_text(ui,{x,finance_top,width,16},"Financial details",colors.accent);
            const float finance_y=finance_top+17;
            const float finance_height=footer-20-finance_y;
            ui.scroll_panel("trade-finance-offer",{x,finance_y,half,finance_height},
                retro::wrap_lines(finance_lines(preview->accounts[0]),half),trade_finance_left);
            ui.scroll_panel("trade-finance-request",{right,finance_y,half,finance_height},
                retro::wrap_lines(finance_lines(preview->accounts[1]),half),trade_finance_right);
        } else {
            const float top=y+24;
            const auto draw_side=[&](float left,PlayerId id,TradeBundle& bundle,std::string& cash,
                std::size_t& selected,std::size_t& offset,std::string_view prefix) {
                const auto control=std::string(prefix);
                side_heading(left,top,id);
                const auto& player=game.player(id);
                const auto cash_label="Cash ("+game.board().currency()+std::to_string(player.cash)+" available)";
                retro::fit_text(ui,{left,top+16,half,13},cash_label,colors.ink);
                if(ui.entry(control+"-cash",{left,top+30,half,20},cash,19)) trade_status.clear();
                std::vector<SpaceId> deeds;
                std::vector<std::string> labels;
                for(const auto& space:game.board().spaces()) if(space.deed&&game.property(space.id).owner==id) {
                    deeds.push_back(space.id);
                    const bool chosen=std::find(bundle.deeds.begin(),bundle.deeds.end(),space.id)!=bundle.deeds.end();
                    std::string label=chosen?"[X] ":"[ ] ";
                    const bool mortgaged=game.property(space.id).mortgage_principal.has_value();
                    if(mortgaged) label+="M ";
                    label+=space.name;
                    if(mortgaged) {
                        const auto choice=std::find_if(trade_draft.mortgage_choices.begin(),trade_draft.mortgage_choices.end(),
                            [&](const auto& d){return d.space==space.id;});
                        if(choice!=trade_draft.mortgage_choices.end()) label+=choice->choice==MortgageTransferChoice::retain?" retain":" redeem";
                    }
                    labels.push_back(std::move(label));
                }
                for(const auto& card:player.jail_cards)
                    labels.push_back((std::find(bundle.jail_cards.begin(),bundle.jail_cards.end(),card)!=bundle.jail_cards.end()?"[X] ":"[ ] ")+card_label(card));
                bool activate=false;
                const float list_top=top+53,list_height=footer-list_top-63;
                (void)ui.list(control+"-assets",{left,list_top,half,list_height},labels,selected,offset,&activate);
                const float toggle_y=list_top+list_height+3;
                if((button(control+"-toggle",{left,toggle_y,half,18},"Add/remove selected",!labels.empty())||activate)&&selected<labels.size()) {
                    if(selected<deeds.size()) {
                        const auto space=deeds[selected];
                        if(std::find(bundle.deeds.begin(),bundle.deeds.end(),space)!=bundle.deeds.end()) {
                            std::erase(bundle.deeds,space);
                            std::erase_if(trade_draft.mortgage_choices,[&](const auto& d){return d.space==space;});
                        } else {
                            bundle.deeds.push_back(space);
                            if(game.rules().mortgage_transfer_mode==MortgageTransferMode::historical_choice&&game.property(space).mortgage_principal)
                                trade_draft.mortgage_choices.push_back({space,MortgageTransferChoice::retain});
                        }
                    } else {
                        const auto card=player.jail_cards[selected-deeds.size()];
                        if(std::find(bundle.jail_cards.begin(),bundle.jail_cards.end(),card)!=bundle.jail_cards.end()) std::erase(bundle.jail_cards,card);
                        else bundle.jail_cards.push_back(card);
                    }
                    trade_status.clear();
                }
                const auto mortgage=selected<deeds.size()?std::find_if(trade_draft.mortgage_choices.begin(),trade_draft.mortgage_choices.end(),
                    [&](const auto& d){return d.space==deeds[selected];}):trade_draft.mortgage_choices.end();
                const bool has_mortgage=mortgage!=trade_draft.mortgage_choices.end();
                const std::string mortgage_label=has_mortgage?(mortgage->choice==MortgageTransferChoice::retain?"Retain mortgage":"Redeem mortgage"):"Mortgage choice";
                if(button(control+"-mortgage",{left,toggle_y+21,half,18},mortgage_label,has_mortgage)) {
                    mortgage->choice=mortgage->choice==MortgageTransferChoice::retain?MortgageTransferChoice::redeem:MortgageTransferChoice::retain;
                    trade_status.clear();
                }
            };
            draw_side(x,trade_draft.proposer,trade_draft.offered,trade_offer_cash,trade_offered,trade_offer_offset,"offer");
            draw_side(right,trade_draft.recipient,trade_draft.requested,trade_request_cash,trade_requested,trade_request_offset,"request");
        }
        if(receipt) {
            if(button("trade-receipt-continue",{x,footer,width,24},"Continue (Space)")) close();
            return;
        }
        const float button_width=(width-15)/4;
        const auto status=trade_status.empty()?(preview?"Review both sides and transfer costs.":"Double-click or add/remove assets; then review."):trade_status;
        retro::fit_text(ui,{x,footer-19,width,17},status,colors.ink);
        if(read_only) {
            if(button("trade-accept",{x,footer,button_width,24},"Accept (Y)")) {answer_trade(true);return;}
            if(button("trade-reject",{x+button_width+5,footer,button_width,24},"Reject (N)")) {answer_trade(false);return;}
            if(button("trade-counter",{x+2*(button_width+5),footer,button_width,24},"Counter (C)")) {start_counter();return;}
        } else if(preview) {
            if(button("trade-send",{x,footer,button_width,24},"Send offer")) {
                const bool sent=response?controller.submit_counter(*shown_trade,trade_preview->terms,*trade_preview):
                    controller.submit_trade(trade_preview->terms,*trade_preview);
                if(sent) {close();return;}
                trade_status="Offer is no longer legal or negotiation limit reached";
            }
            if(button("trade-edit",{x+button_width+5,footer,button_width,24},"Edit terms")) {trade_preview.reset();trade_status.clear();}
        } else if(button("trade-review",{x,footer,button_width,24},"Review")) {
            try {
                trade_draft.offered.cash=trade_cash(trade_offer_cash);
                trade_draft.requested.cash=trade_cash(trade_request_cash);
                trade_preview=game.preview_trade(trade_draft);trade_status.clear();
                trade_review_left=trade_review_right=trade_finance_left=trade_finance_right=0;
            } catch(const std::logic_error& e) {trade_status=e.what();}
              catch(const std::overflow_error& e) {trade_status=e.what();}
        }
        if(button("trade-close",{x+3*(button_width+5),footer,button_width,24},counter_draft?"Cancel counter":"Close")) {
            if(counter_draft) show_trade_response();else close();
        }
    }
    void draw_funding_dialog(TransactionKind kind) {
        const auto& game=controller.game();
        const auto actors=controller.transaction_actors(kind);
        if(actors.empty()) {close();return;}
        const auto actor=actors.front();
        const bool construction=kind==TransactionKind::construction;
        const D mode=construction?D::debt_sell:D::debt_mortgage;
        financial_mode=mode;
        const TradeLayout l(canvas);
        ui.set_palette(retro::PaletteMode::light_center);
        const auto& c=ui.colors();
        ui.dialog(l.rect,construction?"SELL BUILDINGS":"MORTGAGE PROPERTY");
        const auto money=[&](Money n){return game.board().currency()+std::to_string(n);};
        const auto cash=game.player(actor).cash;
        retro::fit_text(ui,{l.x,l.y,l.width,18},game.player(actor).setup.name+" - Cash: "+money(cash),c.ink);
        std::string info=game.pending_debt()?"Debt shortfall: "+money(std::max<Money>(0,game.pending_debt()->amount-cash)):
            game.minimum_bid()?"Minimum bid: "+money(*game.minimum_bid()):"No higher bid possible";
        retro::fit_text(ui,{l.x,l.y+20,l.width,18},info,c.accent);
        std::vector<std::string> labels;std::vector<bool> allowed;
        for(std::size_t i=0;i<financial_deeds.size();++i) {
            const auto id=financial_deeds[i];
            const bool legal=!controller.transaction_error(actor,{mode,id});
            std::string label=std::string(1,property_key(i))+"  "+game.board().by_id(id).name;
            if(legal) label+=" +"+money(construction?game.preview_sell(actor,id).refund_paid:game.board().by_id(id).deed->mortgage_value);
            else if(game.property(id).mortgage_principal) label+=" [M]";
            labels.push_back(std::move(label));allowed.push_back(legal);
        }
        bool activate=false;
        (void)ui.list("funding-deeds",{l.x,l.y+41,l.width,l.footer-l.y-65},labels,transaction_selection,transaction_offset,&activate,&allowed);
        retro::fit_text(ui,{l.x,l.footer-21,l.width,18},financial_status.empty()?"Select a deed or press its key.":financial_status,c.ink);
        if((ui.button("funding-apply",{l.x,l.footer,l.half,24},construction?"Sell selected":"Mortgage selected",!labels.empty())||activate)&&!labels.empty()) {
            apply_financial(transaction_selection);return;
        }
        if(ui.button("funding-close",{l.right,l.footer,l.half,24},"Close")) close();
    }
    void answer_victory(bool keep_playing) {
        try {
            if(keep_playing) controller.continue_solo();
            else if(controller.game().solo_playing()) controller.end_solo();
            victory_acknowledged=true;dirty=true;auto_due=true;close();
            add_log(keep_playing?"Solo play: competitive result preserved":"Game ended");
        } catch(const std::exception& e) {add_log(e.what());}
    }
    void capture_history(bool restored=false) {
        if(!started||history_recorded||!controller.game().competitive_result()) return;
        if(!restored&&SDL_GetTicks()<history_retry_at) return;
        const auto& game=controller.game();
        const auto& result=*game.competitive_result();
        if(!history_time_captured) {
            history_time_captured=true;
            if(!competitive_elapsed&&(!restored||(result.exact&&result.completed_moves==game.completed_moves())))
                competitive_elapsed=session_elapsed;
        }
        if(save_root.empty()) return;
        try {
            auto snapshot=session_snapshot();
            snapshot.presentation.end_ack.reset(); // not needed in a read-only result archive
            (void)record_history(save_root.parent_path()/"history",snapshot);
            history_recorded=true;history_error.clear();
        } catch(const std::exception& e) {
            history_retry_at=SDL_GetTicks()+5000;
            if(history_error!=e.what()) {
                history_error=e.what();
                add_log(std::string("History could not be recorded; will retry: ")+e.what());
            }
        }
    }
    void open_history(Modal page) {
        history_retry_at=0;capture_history();
        history={};history_status.clear();
        history_category=0;history_board=controller.game().board().profile_id()=="uk-classic"?1U:0U;
        history_selected=history_offset=history_detail_offset=0;
        try {
            if(!save_root.empty()) history=load_history(save_root.parent_path()/"history");
            if(history.unreadable) history_status=std::to_string(history.unreadable)+" unreadable game record(s)";
        } catch(const std::exception& e) {history_status=e.what();}
        show(page);
    }
    void draw_statistics() {
        ui.set_palette(retro::PaletteMode::light_center);
        const auto area=retro::board_layout(canvas).interior;
        const SDL_FRect r{area.x+6,area.y+6,area.w-12,area.h-12};
        const float x=r.x+8,y=r.y+28,w=r.w-16,footer=r.y+r.h-32;
        const auto& game=controller.game();
        if(modal==Modal::current_statistics) {
            ui.dialog(r,"Current game statistics");
            std::vector<std::string> names;
            for(const auto& seat:game.players()) names.push_back(seat.setup.name+(seat.active?"":" (out)"));
            if(ui.dropdown("statistics-player",{x,y,w,25},names,stats_player)) stats_offset=0;
            auto lines=retro::current_statistics(game,game.players().at(stats_player).id,controller.pending_go_credit());
            lines.insert(lines.begin(),"Total game moves: "+std::to_string(game.completed_moves())+
                " / Elapsed: "+retro::elapsed_label(session_elapsed));
            ui.scroll_panel("statistics-detail",{x,y+32,w,footer-y-38},retro::wrap_lines(lines,w),stats_offset);
        } else {
            const bool aggregate=modal==Modal::historical_statistics;
            ui.dialog(r,aggregate?"Historical statistics":"Game history");
            const std::vector<std::string> categories{"Human games","AI-only games","Human - intervened","AI-only - intervened","Legacy / inexact"};
            const float half=(w-6)/2;
            const bool category_changed=ui.dropdown("history-category",{x,y,half,25},categories,history_category);
            const bool board_changed=ui.dropdown("history-board",{x+half+6,y,half,25},{"USA - Classic","UK - Classic"},history_board);
            if(category_changed||board_changed) history_selected=history_offset=history_detail_offset=0;
            const auto category=static_cast<HistoryCategory>(history_category);
            const std::string board=history_board?"uk-classic":"us-classic";
            const std::string currency=history_board?"GBP ":"$";
            std::vector<std::string> names,details;
            if(aggregate) {
                auto rows=aggregate_history(history,category,board);
                // Stable profile identifiers survive renames; deleted profiles
                // remain in game records but not the active profile registry.
                std::vector<retro::HumanProfile> profiles;
                try {if(!save_root.empty()) profiles=retro::load_profiles(save_root.parent_path()/"profiles.cfg");}catch(const std::exception&) {}
                for(auto& row:rows) if(row.key.starts_with("human:")) {
                    const auto match=std::find_if(profiles.begin(),profiles.end(),[&](const auto& profile){return row.key=="human:"+std::to_string(profile.id);});
                    row.label=match==profiles.end()?row.label+" (deleted profile)":match->name;
                }
                for(const auto& row:rows) names.push_back(row.label+" ("+std::to_string(row.games)+")");
                if(ui.list("history-list",{x,y+32,half,footer-y-56},names,history_selected,history_offset)) history_detail_offset=0;
                if(history_selected<rows.size()) details=retro::aggregate_details(rows[history_selected],currency);
            } else {
                std::vector<const HistoricalGame*> games;
                for(const auto& record:history.games) if(record.category==category&&record.board==board) {
                    games.push_back(&record);
                    std::string label="Draw";
                    for(const auto& seat:record.seats) if(winner(record.outcome,seat.result.player)) {label=seat.result.name;break;}
                    names.push_back(label+" - "+std::to_string(record.moves)+" moves");
                }
                if(ui.list("history-list",{x,y+32,half,footer-y-56},names,history_selected,history_offset)) history_detail_offset=0;
                if(history_selected<games.size()) details=retro::result_summary(*games[history_selected],true);
            }
            if(names.empty()) details={"No records for this selection."};
            ui.scroll_panel("history-detail",{x+half+6,y+32,half,footer-y-56},retro::wrap_lines(details,half),history_detail_offset);
            retro::fit_text(ui,{x,footer-20,w,16},history_status.empty()?
                (aggregate?"Guests and modified seats are excluded from aggregates.":"First completed result per saved game lineage."):history_status,ui.colors().muted);
        }
        if(ui.button("statistics-close",{x,footer,w,25},"Close")) close();
    }
    void draw_victory() {
        ui.set_palette(retro::PaletteMode::light_center);
        const auto& game=controller.game();
        if(!game.competitive_result()) {close();return;}
        const auto& result=*game.competitive_result();
        const auto& outcome=result.outcome;
        const auto area=retro::board_layout(canvas).interior;
        const SDL_FRect r{area.x+8,area.y+8,area.w-16,area.h-16};
        const float x=r.x+14,y=r.y+42,width=r.w-28;
        const auto& colors=ui.colors();
        ui.dialog(r,outcome.kind==VictoryKind::winner?"VICTORY!":outcome.kind==VictoryKind::shared?"SHARED VICTORY":"GAME RESULT");
        const float footer=r.y+r.h-36,half=(width-8)/2;
        const auto summary=retro::result_summary(historical_game(session_snapshot()));
        const float height=std::max(24.0F,footer-y-30);
        ui.scroll_panel("victory-summary",{x,y,width,height},retro::wrap_lines(summary,width),victory_offset);
        if(game.can_continue_solo()) {
            retro::fit_text(ui,{x,footer-25,width,18},"Solo play does not change the competitive result.",colors.ink);
            if(ui.button("victory-continue",{x,footer,half,26},"Continue Playing")) {answer_victory(true);return;}
            if(ui.button("victory-end",{x+half+8,footer,half,26},"End Game")) answer_victory(false);
        } else if(ui.button("victory-end",{x,footer,width,26},"End Game")) answer_victory(false);
    }
    static std::vector<std::string> rule_categories() {
        return {"General & Economic","Property & Construction","Jail & Trading",
            "Cards & Decks","Game Length & Victory","Special Rules","Advanced Game Controls"};
    }
    std::vector<const retro::RuleField*> live_rule_fields() const {
        std::vector<const retro::RuleField*> fields;
        for(const auto& f:retro::rule_fields())
            if(static_cast<std::size_t>(f.category)==rule_category) fields.push_back(&f);
        return fields;
    }
    bool editable_rule(const retro::RuleField& f) const {
        const auto policy=rule_catalog()[static_cast<std::size_t>(f.id)].policy;
        return policy!=RuleChangePolicy::setup_only&&
            (policy!=RuleChangePolicy::advanced_only||controller.game().rules().advanced_controls_enabled);
    }
    void refresh_rule_value() {
        rule_value=live_rule_fields().at(rule_selection)->get(rule_draft);
    }
    void open_rule_editor() {
        pending_rule_editor=false;
        rule_draft=controller.game().rules();rule_preview.reset();
        rule_category=rule_selection=rule_offset=rule_review_offset=0;
        rule_status.clear();refresh_rule_value();show(Modal::edit_rules);
    }
    void request_rule_editor() {
        if(pending_rule_editor) {
            pending_rule_editor=false;add_log("Queued rule editing cancelled.");close();return;
        }
        if(controller.game().phase()==TurnPhase::finished) {
            notice="The game has ended; rules cannot be changed.";show(Modal::notice);return;
        }
        if(controller.can_edit_rules()&&(!controller.game().competitive_result()||victory_acknowledged)) {
            open_rule_editor();return;
        }
        pending_rule_editor=true;close();
        add_log("Rule editor queued for the next pre-roll boundary.");
    }
    bool stage_rule_value() {
        const auto& f=*live_rule_fields().at(rule_selection);
        if(!editable_rule(f)) return true;
        try {
            auto candidate=rule_draft;
            f.set(candidate,rule_value);
            rule_draft=std::move(candidate);
            rule_status.clear();refresh_rule_value();return true;
        } catch(const std::exception& e) {rule_status=e.what();return false;}
    }
    void review_live_rules() {
        if(!stage_rule_value()) return;
        try {
            auto preview=controller.preview_rule_changes(rule_draft);
            if(preview.changes.empty()) {rule_status="No rule changes to apply.";return;}
            rule_preview=std::move(preview);rule_review_offset=0;rule_status.clear();ui.reset_focus();
        } catch(const std::exception& e) {rule_status=e.what();}
    }
    void confirm_live_rules() {
        if(!rule_preview) return;
        try {
            controller.apply_rule_changes(rule_draft,*rule_preview);dirty=true;
            for(const auto& change:rule_preview->changes) {
                const auto& fields=retro::rule_fields();
                const auto it=std::find_if(fields.begin(),fields.end(),[&](const auto& f){return f.id==change.id;});
                if(it!=fields.end()) add_log("Rule changed: "+it->label+" ("+change.before+" -> "+change.after+")");
            }
            rule_preview.reset();actions.clear();selection=action_offset=0;close();
        } catch(const std::exception& e) {rule_preview.reset();rule_status=e.what();ui.reset_focus();}
    }
    void draw_rule_editor() {
        const auto area=retro::board_layout(canvas).interior;
        const SDL_FRect r{area.x+5,area.y+5,area.w-10,area.h-10};
        const float x=r.x+10,w=r.w-20,y=r.y+29,button_y=r.y+r.h-32;
        ui.set_palette(retro::PaletteMode::light_center);
        ui.dialog(r,rule_preview?"Confirm rule changes":"Edit current game rules");
        const auto half=(w-6)/2;
        if(rule_preview) {
            std::vector<std::string> rows;
            for(const auto& change:rule_preview->changes) {
                const auto& fields=retro::rule_fields();
                const auto it=std::find_if(fields.begin(),fields.end(),[&](const auto& f){return f.id==change.id;});
                if(it!=fields.end())
                    rows.push_back(it->label+": "+it->get(controller.game().rules())+" -> "+it->get(rule_draft));
            }
            rows.push_back("");rows.push_back("Changes apply from this point onward.");
            if(rule_preview->ends_game) rows.push_back("This change ends solo play.");
            ui.scroll_panel("live-rule-review",{x,y,w,button_y-y-6},retro::wrap_lines(rows,w),rule_review_offset);
            if(ui.button("live-rule-back",{x,button_y,half,24},"Back")) {rule_preview.reset();ui.reset_focus();}
            if(ui.button("live-rule-confirm",{x+half+6,button_y,half,24},"Confirm changes")) confirm_live_rules();
        } else {
            auto category=rule_category;
            if(ui.cycle("live-rule-category",{x,y,w,25},rule_categories(),category)) {
                if(stage_rule_value()) {rule_category=category;rule_selection=rule_offset=0;refresh_rule_value();}
            }
            const auto fields=live_rule_fields();
            std::vector<std::string> rows;
            for(const auto* f:fields) rows.push_back(f->label+": "+f->get(rule_draft)+
                (!editable_rule(*f)?" [Locked]":f->get(rule_draft)!=f->get(controller.game().rules())?" *":""));
            const float edit_y=button_y-91;
            auto next=rule_selection;
            if(ui.list("live-rule-fields",{x,y+31,w,edit_y-y-36},rows,next,rule_offset)) {
                if(stage_rule_value()) {rule_selection=next;refresh_rule_value();}
            }
            const auto& f=*fields.at(rule_selection);
            const bool editable=editable_rule(f);
            retro::fit_text(ui,{x,edit_y,w,14},f.label,ui.colors().accent);
            if(!editable) {
                retro::fit_text(ui,{x,edit_y+16,w,25},f.get(rule_draft)+" - "+
                    (rule_catalog()[static_cast<std::size_t>(f.id)].policy==RuleChangePolicy::setup_only?
                    "Locked when the game begins":"Advanced Game Controls required"),ui.colors().ink);
            } else if(f.choices.empty()) {
                (void)ui.entry("live-rule-value",{x,edit_y+16,w*0.65F,25},rule_value,24);
                if(ui.button("live-rule-set",{x+w*0.67F,edit_y+16,w*0.33F,25},"Set value")) (void)stage_rule_value();
            } else {
                const auto it=std::find(f.choices.begin(),f.choices.end(),rule_value);
                auto selected=static_cast<std::size_t>(it-f.choices.begin());
                if(ui.cycle("live-rule-choice",{x,edit_y+16,w,25},f.choices,selected)) {
                    rule_value=f.choices.at(selected);(void)stage_rule_value();
                }
            }
            const auto count=changed_rules(controller.game().rules(),rule_draft).size();
            const auto status=rule_status.empty()?std::to_string(count)+" staged changes; * = changed. Locked rules are read-only.":rule_status;
            retro::fit_text(ui,{x,edit_y+45,w,40},status,ui.colors().focus);
            if(ui.button("live-rule-cancel",{x,button_y,half,24},"Cancel")) close();
            if(ui.button("live-rule-review-button",{x+half+6,button_y,half,24},"Review changes")) review_live_rules();
        }
        ui.set_palette(retro::PaletteMode::dark);
    }
    void reset_save_tracking() {
        current_save.clear();pending_file.reset();after_save.reset();dirty=true;
        auto_due=auto_failed=auto_final_written=false;last_auto_move=controller.game().completed_moves();
        session_elapsed=last_auto_time=0;
    }
    bool has_saves() const {
        try {return !retro::list_saves(save_root).empty();}catch(const std::exception&) {return false;}
    }
    bool safe_file_boundary() const {
        return !started||recovery_mode||(!rent_evasion_result&&controller.persistence_ready());
    }
#ifdef _WIN32
    void start_update_check(bool manual) {
        if(!retro::update::installed_directory()) {
            if(manual) (void)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"Check for Updates",
                "Automatic updates require the installed Windows version. Portable copies are not modified.",window);
            return;
        }
        if(update_job.valid()||update_result) {
            if(manual) (void)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"Check for Updates",
                "An update check or download is already running.",window);
            return;
        }
        update_manual=manual;update_downloading=false;
        update_job=std::async(std::launch::async,[] {
            return retro::update::check(property_game::detail::build_version);
        });
    }
    bool update_confirm(const char* title,const std::string& text,const char* affirmative) {
        const SDL_MessageBoxButtonData buttons[]={
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,0,"Later"},
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,1,affirmative}};
        const SDL_MessageBoxData dialog{SDL_MESSAGEBOX_INFORMATION,window,title,text.c_str(),2,buttons,nullptr};
        int selected=0;
        return SDL_ShowMessageBox(&dialog,&selected)&&selected==1;
    }
    // Poll outside rendering and never perform a network operation or show
    // an update prompt during a mandatory gameplay decision or modal edit.
    bool poll_updates() {
        if(update_job.valid()&&update_job.wait_for(std::chrono::seconds(0))==std::future_status::ready)
            update_result=update_job.get();
        if(!update_result||!running||pending_file||after_save||open_menu||!safe_file_boundary()||
           (modal!=Modal::none&&modal!=Modal::startup&&!(modal==Modal::new_game&&!started)))
            return false;
        auto result=std::move(*update_result);update_result.reset();
        if(!result.error.empty()) {
            if(update_manual||update_downloading)
                (void)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Update failed",result.error.c_str(),window);
            return true;
        }
        if(!result.offer) {
            if(update_manual) (void)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"Check for Updates",
                "No newer compatible release is available.",window);
            return true;
        }
        if(result.installer.empty()) {
            if(update_confirm("Update available","Monopoly Retro "+result.offer->tag+
                    " is available. Download the verified Windows installer?","Download")) {
                update_downloading=true;
                update_job=std::async(std::launch::async,[offer=*result.offer] {return retro::update::download(offer);});
            }
            return true;
        }
        const auto clean_download=[&] {std::error_code ec;std::filesystem::remove(result.installer,ec);
            std::filesystem::remove(result.installer.parent_path(),ec);};
        const bool save_required=started&&dirty;
        if(!update_confirm("Install update",save_required?
            "The installer is verified. Save a recovery copy of the current game, install the update and restart?":
            "The installer is verified. Install the update and restart Monopoly Retro?",
            save_required?"Save and install":"Install")) {clean_download();return true;}
        try {
            if(save_required) {
                write_update_recovery();
                add_log("Recovery game saved before update.");
            }
            std::string error;
            if(!retro::update::launch(result.installer,*result.offer,error)) throw std::runtime_error(error);
            running=false;
        } catch(const std::exception& e) {
            clean_download();
            (void)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Update not installed",e.what(),window);
        }
        return true;
    }
#endif
    SavedSession session_snapshot() const {
        SessionPresentation p;
        for(std::size_t i=0;i<p.colors.size();++i) {
            p.colors[i]=static_cast<std::uint8_t>(appearance.colors[i]);
            p.shapes[i]=static_cast<std::uint8_t>(appearance.shapes[i]);
        }
        p.elapsed_ms=session_elapsed;p.victory_acknowledged=victory_acknowledged;
        p.competitive_elapsed_ms=competitive_elapsed;
        p.end_ack=controller.end_ack_actor();
        return {controller.game(),p};
    }
    void write_current(const std::filesystem::path& path) {
        if(save_root.empty()) throw SaveError("Save directory unavailable");
        if(!started||!safe_file_boundary()) throw SaveError("Wait for the current action to finish");
        std::filesystem::create_directories(path.parent_path());
        save_session(session_snapshot(),path);
    }
    // Keep update recovery separate from the active save and autosave.
    std::filesystem::path write_update_recovery() {
        if(save_root.empty()) throw SaveError("Save directory unavailable");
        const auto backup=save_root/"manual"/("Before update "+std::to_string(new_game_seed())+".mretro");
        if(std::filesystem::exists(backup)) throw SaveError("Recovery save already exists; retry update");
        write_current(backup);
        return backup;
    }
    void toggle_autosave() {
        settings.autosave=!settings.autosave;auto_failed=false;
        if(!settings.autosave) auto_due=false;
        else if(started) auto_due=true;
        add_log(settings.autosave?"Autosave enabled":"Autosave disabled");
    }
    void maybe_autosave() {
        if(!started||!settings.autosave||save_root.empty()||auto_failed) return;
        const auto& game=controller.game();
        if((game.phase()==TurnPhase::awaiting_roll||game.phase()==TurnPhase::between_turns||
            game.phase()==TurnPhase::finished)&&game.consecutive_doubles()==0&&
            game.completed_moves()>last_auto_move) auto_due=true;
        if(game.phase()==TurnPhase::finished&&!auto_final_written) auto_due=true;
        if(!auto_due||!safe_file_boundary()) return;
        const auto now=SDL_GetTicks();
        // Fast batches can complete many turns in a single frame. Keep the
        // latest settled snapshot and coalesce writes to preserve throughput.
        if(controller.fast_mode()&&now-last_auto_time<1000U) return;
        try {
            write_current(save_root/"autosave.mretro");
            last_auto_move=game.completed_moves();last_auto_time=now;auto_due=false;
            auto_final_written=game.phase()==TurnPhase::finished;
        } catch(const std::exception& e) {
            auto_failed=true;add_log(std::string("Autosave failed: ")+e.what());
        }
    }
    void load_path(const std::filesystem::path& path) {
        try {
            auto saved=load_session(path); // validate completely before replacing
            const auto p=saved.presentation;
            controller.restore_game(std::move(saved.game),p.end_ack);
            started=true;clear_presentation("Loaded game");reset_save_tracking();
            for(std::size_t i=0;i<p.colors.size();++i) {
                appearance.colors[i]=p.colors[i];appearance.shapes[i]=p.shapes[i];
            }
            session_elapsed=p.elapsed_ms;victory_acknowledged=p.victory_acknowledged;
            competitive_elapsed=p.competitive_elapsed_ms;
            capture_history(true);
            dirty=false;auto_final_written=controller.game().phase()==TurnPhase::finished;
            if(path.parent_path()==save_root/"manual") current_save=path;
            if(controller.game().pending_landing()) dice=controller.game().pending_landing()->dice;
        } catch(const std::exception& e) {
            if(modal==Modal::save_browser) save_status=e.what();
            else {notice=std::string("Cannot load game: ")+e.what();show(Modal::notice);}
        }
    }
    void refresh_save_details() {
        save_details.clear();save_detail_offset=0;
        if(save_selection>=save_entries.size()) return;
        const auto& entry=save_entries[save_selection];
        save_details.push_back(retro::save_date(entry.modified));
        try {
            const auto saved=load_session(entry.path);
            const auto& game=saved.game;
            save_details.push_back("Board: "+game.board().profile_id());
            save_details.push_back("Elapsed: "+retro::elapsed_label(saved.presentation.elapsed_ms));
            save_details.push_back("Moves: "+std::to_string(game.completed_moves()));
            save_details.push_back(game.solo_playing()?"Solo play":game.phase()==TurnPhase::finished?"Game finished":
                game.current_player()?"Turn: "+game.player(*game.current_player()).setup.name:"Rolling for order");
            for(const auto& player:game.players()) save_details.push_back(player.setup.name+(player.active?"":" (out)"));
        } catch(const std::exception& e) {save_details.push_back(std::string("Unreadable: ")+e.what());}
    }
    void open_save_browser(bool for_save) {
        saving=for_save;save_status.clear();save_name.clear();save_selection=save_offset=0;
        save_entries.clear();save_details.clear();
        try {
            save_entries=retro::list_saves(save_root);
            if(for_save) std::erase_if(save_entries,[](const auto& entry){return entry.kind!=retro::SaveKind::manual;});
            if(for_save&&!current_save.empty()) save_name=retro::save_display_name(current_save);
            refresh_save_details();
        } catch(const std::exception& e) {save_status=e.what();}
        show(Modal::save_browser);
    }
    void return_from_files() {
        shown_trade.reset();
        if(started) close();
        else if(has_saves()) show(Modal::startup);
        else open_setup();
    }
    void cancel_file_dialog() {after_save.reset();pending_file.reset();return_from_files();}
    void cancel_file_confirmation() {
        if(confirm_from_browser) show(Modal::save_browser);
        else cancel_file_dialog();
    }
    void perform_destructive(FileAction action) {
        if(action==FileAction::quit) {running=false;return;}
        if(action==FileAction::new_game) {open_setup();return;}
        if(action==FileAction::load) {open_save_browser(false);return;}
        try {
            if(action==FileAction::quick_load) {
                load_path(save_root/"quick.mretro");return;
            }
            const auto entries=retro::list_saves(save_root);
            if(entries.empty()) throw SaveError("No saved games");
            load_path(entries.front().path);
        } catch(const std::exception& e) {notice=e.what();show(Modal::notice);}
    }
    void complete_save(const std::filesystem::path& path) {
        try {
            write_current(path);
            if(path.parent_path()==save_root/"manual") current_save=path;
            dirty=false;add_log("Game saved: "+(path==save_root/"quick.mretro"?std::string("Quick Save"):retro::save_display_name(path)));
            const auto next=after_save;after_save.reset();return_from_files();
            if(next) perform_destructive(*next);
        } catch(const std::exception& e) {
            save_status=e.what();
            if(modal==Modal::save_confirm&&confirm_from_browser) show(Modal::save_browser);
            else if(modal!=Modal::save_browser) {after_save.reset();shown_trade.reset();notice=save_status;show(Modal::notice);}
        }
    }
    void choose_save_path(const std::filesystem::path& path,bool from_browser) {
        try {
            if(std::filesystem::exists(path)) {
                confirmed_path=path;delete_confirmation=false;confirm_from_browser=from_browser;
                show(Modal::save_confirm);
            } else complete_save(path);
        } catch(const std::exception& e) {save_status=e.what();if(!from_browser) {after_save.reset();notice=save_status;show(Modal::notice);}}
    }
    void begin_save(FileAction action) {
        if(!started||save_root.empty()) {after_save.reset();notice="No active game or save directory";show(Modal::notice);return;}
        if(action==FileAction::quick_save) {choose_save_path(save_root/"quick.mretro",false);return;}
        if(action==FileAction::save&&!current_save.empty()) {choose_save_path(current_save,false);return;}
        open_save_browser(true);
    }
    void begin_file(FileAction action) {
        pending_file.reset();
        if(action==FileAction::save||action==FileAction::save_as||action==FileAction::quick_save) {
            begin_save(action);return;
        }
        if(started&&dirty) {after_save=action;show(Modal::unsaved);return;}
        perform_destructive(action);
    }
    void request_file(FileAction action) {
        if(modal==Modal::unsaved||modal==Modal::save_confirm) return;
        if(modal==Modal::transaction) close();
        if(!safe_file_boundary()) {
            pending_file=action;add_log("File operation queued until the current action is settled.");
            if(modal!=Modal::none) {shown_trade.reset();close();}
            return;
        }
        begin_file(action);
    }
    void confirm_file_operation() {
        if(!delete_confirmation) {complete_save(confirmed_path);return;}
        try {
            if(!std::filesystem::remove(confirmed_path)) throw SaveError("Save no longer exists");
            if(current_save==confirmed_path) {current_save.clear();dirty=true;}
            open_save_browser(saving);save_status="Save deleted.";
        } catch(const std::exception& e) {show(Modal::save_browser);save_status=e.what();}
    }
    void draw_files() {
        const auto area=retro::board_layout(canvas).interior;
        const SDL_FRect r{area.x+6,area.y+6,area.w-12,area.h-12};
        const float x=r.x+10,w=r.w-20,y=r.y+32,footer=r.y+r.h-32,half=(w-6)/2;
        ui.set_palette(retro::PaletteMode::light_center);
        if(modal==Modal::startup) {
            ui.dialog(r,"Monopoly");
            const float bw=std::min(w,300.0F),bx=x+(w-bw)/2;
            if(ui.button("startup-continue",{bx,y+8,bw,28},"Continue latest game",has_saves())) request_file(FileAction::continue_game);
            if(ui.button("startup-new",{bx,y+44,bw,28},"New Game")) request_file(FileAction::new_game);
            if(ui.button("startup-load",{bx,y+80,bw,28},"Load Game")) request_file(FileAction::load);
            if(ui.button("startup-quit",{bx,y+116,bw,28},"Quit")) request_file(FileAction::quit);
        } else if(modal==Modal::unsaved) {
            ui.dialog(r,"Unsaved game");
            retro::fit_text(ui,{x,y,w,50},"Save your current game before leaving it?",ui.colors().ink);
            const float third=(w-12)/3;
            if(ui.button("unsaved-save",{x,footer,third,24},"Save")) begin_save(FileAction::save);
            if(ui.button("unsaved-discard",{x+third+6,footer,third,24},"Discard")) {
                const auto next=after_save;after_save.reset();if(next) perform_destructive(*next);
            }
            if(ui.button("unsaved-cancel",{x+2*(third+6),footer,third,24},"Cancel")) cancel_file_dialog();
        } else if(modal==Modal::save_confirm) {
            ui.dialog(r,delete_confirmation?"Delete saved game":"Overwrite saved game");
            const auto name=confirmed_path==save_root/"quick.mretro"?std::string("Quick Save"):
                confirmed_path==save_root/"autosave.mretro"?std::string("Autosave"):retro::save_display_name(confirmed_path);
            retro::fit_text(ui,{x,y,w,48},(delete_confirmation?"Permanently delete ":"Replace existing save ")+name+"?",ui.colors().ink);
            if(ui.button("file-confirm-no",{x,footer,half,24},"Cancel")) cancel_file_confirmation();
            if(ui.button("file-confirm-yes",{x+half+6,footer,half,24},delete_confirmation?"Delete":"Overwrite")) confirm_file_operation();
        } else {
            ui.dialog(r,saving?"Save game as":"Load saved game");
            const float panel_bottom=footer-(saving?61.0F:27.0F);
            std::vector<std::string> names;
            for(const auto& entry:save_entries) names.push_back(entry.name+(entry.kind==retro::SaveKind::automatic?" [Auto]":entry.kind==retro::SaveKind::quick?" [Quick]":""));
            bool activate=false;
            if(ui.list("saved-games",{x,y,half,panel_bottom-y},names,save_selection,save_offset,&activate)) {
                if(saving&&save_selection<save_entries.size()) save_name=save_entries[save_selection].name;
                refresh_save_details();
            }
            ui.scroll_panel("save-details",{x+half+6,y,half,panel_bottom-y},retro::wrap_lines(save_details,half),save_detail_offset);
            if(saving) {
                if(activate&&save_selection<save_entries.size()) save_name=save_entries[save_selection].name;
                (void)ui.entry("save-name",{x,panel_bottom+6,w,24},save_name,48);
            }
            retro::fit_text(ui,{x,footer-21,w,18},save_status.empty()?(saving?"Enter a name for this game.":"Choose a saved game."):save_status,ui.colors().ink);
            const float third=(w-12)/3;
            if(ui.button("saved-cancel",{x,footer,third,24},"Cancel")) cancel_file_dialog();
            if(ui.button("saved-delete",{x+third+6,footer,third,24},"Delete",!save_entries.empty())) {
                confirmed_path=save_entries.at(save_selection).path;delete_confirmation=true;confirm_from_browser=true;
                show(Modal::save_confirm);
            }
            if(ui.button("saved-primary",{x+2*(third+6),footer,third,24},saving?"Save":"Load",saving||!save_entries.empty())||activate) {
                if(saving) {
                    try {
                        auto path=retro::named_save_path(save_root,save_name);
                        if(save_selection<save_entries.size()&&save_entries[save_selection].name==save_name)
                            path=save_entries[save_selection].path;
                        choose_save_path(path,true);
                    } catch(const std::exception& e) {save_status=e.what();}
                } else if(save_selection<save_entries.size()) load_path(save_entries[save_selection].path);
            }
        }
        ui.set_palette(retro::PaletteMode::dark);
    }

    bool can_resign() const {
        const auto actor=controller.game().current_player();
        return controller.can_edit_rules()&&actor&&controller.game().player(*actor).setup.controller==ControllerKind::human;
    }
    static const std::vector<std::string>& advanced_fields() {
        static const std::vector<std::string> fields{
            "Cash","Relocate (no landing effect)","Next throw (e.g. 3+4)","Luck (-100 to 100)",
            "AI difficulty","Controller / personality","Never sell (0/1)","Sell willingness (%)",
            "Observant (%)","Cheat probability (%)","Remaining cheat attempts","Stupid policy (0/1)",
            "Auto-unmortgage (0/1)",
            "Eliminate player","Request first stalemate intervention","Export diagnostic log"};
        return fields;
    }
    std::vector<PlayerId> advanced_players() const {
        std::vector<PlayerId> ids;
        for(const auto& p:controller.game().players()) if(p.active) ids.push_back(p.id);
        return ids;
    }
    void refresh_advanced_value() {
        const auto ids=advanced_players();
        if(ids.empty()) return;
        advanced_seat=std::min(advanced_seat,ids.size()-1);
        const auto& p=controller.game().player(ids[advanced_seat]);
        const auto& a=p.advanced;
        advanced_value.clear();advanced_choice=0;advanced_confirm=false;advanced_status.clear();
        switch(advanced_field) {
        case 0: advanced_value=std::to_string(p.cash);break;
        case 1: advanced_choice=controller.game().board().position_of(p.location);break;
        case 2: if(p.next_throw) advanced_value=std::to_string(p.next_throw->first)+"+"+std::to_string(p.next_throw->second);break;
        case 3: advanced_value=std::to_string(signed_luck(a));break;
        case 4: if(p.personality) advanced_choice=static_cast<std::size_t>(p.personality->difficulty);break;
        case 5:
            if(p.setup.controller==ControllerKind::random_ai) advanced_choice=1;
            else if(p.setup.controller==ControllerKind::predefined_ai) {
                const std::array<std::string_view,4> ids_for_profile{"easy","normal","hard","stupid"};
                const auto it=std::find(ids_for_profile.begin(),ids_for_profile.end(),p.setup.personality_id.value_or(""));
                advanced_choice=it==ids_for_profile.end()?1:static_cast<std::size_t>(it-ids_for_profile.begin())+2;
            }
            break;
        case 6: advanced_value=std::to_string(a.never_sell);break;
        case 7: advanced_value=std::to_string(a.sell_willingness);break;
        case 8: advanced_value=std::to_string(a.observant);break;
        case 9: advanced_value=std::to_string(a.cheat_probability);break;
        case 10: advanced_value=std::to_string(a.cheats_left);break;
        case 11: advanced_value=std::to_string(a.stupid);break;
        case 12: advanced_value=std::to_string(a.unmortgage);break;
        default: break;
        }
    }
    void open_advanced_editor() {
        pending_advanced_editor=false;advanced_seat=advanced_field=0;refresh_advanced_value();show(Modal::advanced);
    }
    void request_advanced_editor() {
        if(pending_advanced_editor) {pending_advanced_editor=false;add_log("Queued advanced editing cancelled.");close();return;}
        if(!controller.game().advanced_controls_enabled()||controller.game().phase()==TurnPhase::finished) {
            notice="Advanced Game Controls require setup authorization and a live game.";show(Modal::notice);return;
        }
        if(controller.can_edit_rules()&&(!controller.game().competitive_result()||victory_acknowledged)) {open_advanced_editor();return;}
        pending_advanced_editor=true;close();add_log("Advanced editor queued for the next pre-roll boundary.");
    }
    static Money advanced_number(std::string_view v,Money low,Money high) {
        Money n{};const auto res=std::from_chars(v.data(),v.data()+v.size(),n);
        if(res.ec!=std::errc{}||res.ptr!=v.data()+v.size()||n<low||n>high)
            throw std::invalid_argument("Enter a valid value within the permitted range.");
        return n;
    }
    void apply_advanced_field() {
        try {
            if(!controller.can_edit_rules()||!controller.game().advanced_controls_enabled())
                throw std::logic_error("Wait for an authorized pre-roll boundary.");
            const auto id=advanced_players().at(advanced_seat);
            const auto& player=controller.game().player(id);
            AdvancedEdit edit;edit.player=id;edit.settings=player.advanced;
            const auto n=[&](Money low,Money high){return advanced_number(advanced_value,low,high);};
            const auto u=[&](Money low,Money high){return static_cast<std::uint32_t>(n(low,high));};
            switch(advanced_field) {
            case 0: edit.action=AdvancedAction::cash;edit.cash=n(0,std::numeric_limits<Money>::max());break;
            case 1: edit.action=AdvancedAction::relocate;edit.space=controller.game().board().at_position(advanced_choice).id;break;
            case 2: {
                edit.action=AdvancedAction::next_throw;
                if(!advanced_value.empty()) {
                    const auto pos=advanced_value.find('+');
                    if(pos==std::string::npos) throw std::invalid_argument("Enter two dice separated by +, or leave blank to clear.");
                    const auto sides=controller.game().rules().dice_sides;
                    edit.roll=DiceRoll{static_cast<std::uint32_t>(advanced_number(std::string_view(advanced_value).substr(0,pos),1,sides)),
                        static_cast<std::uint32_t>(advanced_number(std::string_view(advanced_value).substr(pos+1),1,sides))};
                }
                break;
            }
            case 3: edit.action=AdvancedAction::luck;edit.luck=static_cast<int>(n(-100,100));break;
            case 4: edit.action=AdvancedAction::difficulty;edit.difficulty=static_cast<AiDifficulty>(advanced_choice);break;
            case 5: {
                edit.action=AdvancedAction::controller;
                edit.controller=advanced_choice==0?ControllerKind::human:advanced_choice==1?ControllerKind::random_ai:ControllerKind::predefined_ai;
                const std::array<std::string,4> profiles{"easy","normal","hard","stupid"};
                if(advanced_choice>=2) edit.personality=profiles.at(advanced_choice-2);
                break;
            }
            case 13: edit.action=AdvancedAction::eliminate;edit.confirmed=advanced_confirm;
                if(!advanced_confirm) {advanced_confirm=true;advanced_status="Confirm permanent elimination of this player.";return;}break;
            case 14: edit.action=AdvancedAction::first_stalemate;
                if(!advanced_confirm) {advanced_confirm=true;advanced_status="Confirm request for the intervention.";return;}
                break;
            case 15: {
                if(controller.game().diagnostic_events().empty()) throw std::logic_error("No diagnostic events recorded.");
                std::filesystem::create_directories(save_root);
                auto path=save_root/("diagnostic-"+std::to_string(controller.game().initial_seed())+".log");
                for(unsigned i=1;std::filesystem::exists(path);++i)
                    path=save_root/("diagnostic-"+std::to_string(controller.game().initial_seed())+"-"+std::to_string(i)+".log");
                const auto result=controller.game().append_diagnostics(path,0);
                if(result.error) throw std::runtime_error(*result.error);
                advanced_status="Exported: "+path.filename().string();return;
            }
            default:
                edit.action=AdvancedAction::settings;
                switch(advanced_field) {
                case 6: edit.settings.never_sell=n(0,1)!=0;break;
                case 7: edit.settings.sell_willingness=u(0,100);break;
                case 8: edit.settings.observant=u(0,99);break;
                case 9: edit.settings.cheat_probability=u(0,100);break;
                case 10: edit.settings.cheats_left=static_cast<std::uint64_t>(n(0,std::numeric_limits<Money>::max()));break;
                case 11: edit.settings.stupid=n(0,1)!=0;break;
                case 12: edit.settings.unmortgage=n(0,1)!=0;break;
                default: throw std::logic_error("Unknown advanced field");
                }
            }
            controller.apply_advanced(edit);dirty=true;auto_due=true;
            add_log("Advanced control applied: "+advanced_fields().at(advanced_field));
            if(!controller.can_edit_rules()) {close();return;}
            refresh_advanced_value();advanced_status="Applied.";
        } catch(const std::exception& e) {advanced_confirm=false;advanced_status=e.what();}
    }
    void draw_advanced(const SDL_FRect& r) {
        const float x=r.x+20,y=r.y+48;
        std::vector<std::string> names;
        for(const auto id:advanced_players()) names.push_back(controller.game().player(id).setup.name);
        if(names.empty()) {close();return;}
        if(ui.cycle("advanced-seat",{x,y,512,28},names,advanced_seat)) refresh_advanced_value();
        if(ui.cycle("advanced-field",{x,y+40,512,28},advanced_fields(),advanced_field)) refresh_advanced_value();
        if(advanced_field==1) {
            std::vector<std::string> spaces;
            for(const auto& space:controller.game().board().spaces()) spaces.push_back(space.name);
            (void)ui.cycle("advanced-space",{x,y+81,512,28},spaces,advanced_choice);
        } else if(advanced_field==4) (void)ui.cycle("advanced-level",{x,y+81,512,28},{"Easy","Normal","Hard"},advanced_choice);
        else if(advanced_field==5) (void)ui.cycle("advanced-controller",{x,y+81,512,28},{"Human","Random AI","Easy","Normal","Hard","Stupid"},advanced_choice);
        else if(advanced_field<13) (void)ui.entry("advanced-value",{x,y+81,512,28},advanced_value,32);
        if(advanced_field==2) ui.text(x,y+121,"Blank clears the queued throw.");
        else if(advanced_field==15) ui.text(x,y+121,"Exports recorded diagnostics into the save directory.");
        ui.text(x,y+151,"Changes are audited and may affect historical eligibility.");
        ui.text(x,y+171,"Remaining cheat attempts cannot be replenished.");
        ui.scroll_panel("advanced-status",{x,y+196,512,61},retro::wrap_lines({advanced_status},512),help_offset);
        if(ui.button("advanced-apply",{x,y+265,252,28},advanced_confirm?"Confirm":"Apply",controller.can_edit_rules())) apply_advanced_field();
        if(ui.button("advanced-close",{x+260,y+265,252,28},"Close")) close();
    }
    SDL_FRect purchase_warning_rect() const {
        const auto area=retro::board_layout(canvas).interior;
        const float w=std::min(350.0F,area.w-12),h=std::min(191.0F,area.h-12);
        return {area.x+(area.w-w)/2,area.y+(area.h-h)/2,w,h};
    }
    void draw_modal() {
        if(modal==Modal::none) return;
        if(modal==Modal::purchase_warning) {
            const auto r=purchase_warning_rect();
            ui.set_palette(retro::PaletteMode::light_center);
            ui.dialog(r,"Insufficient funds");
            const SDL_FRect body{r.x+8,r.y+24,r.w-16,r.h-62};
            ui.scroll_panel("purchase-warning-text",body,retro::wrap_lines(purchase_warning,body.w),help_offset);
            if(ui.button("purchase-warning-ok",{r.x+8,r.y+r.h-33,r.w-16,25},"OK (Space)")) close();
            return;
        }
        if(modal==Modal::startup||modal==Modal::save_browser||modal==Modal::save_confirm||modal==Modal::unsaved) {draw_files();return;}
        if(modal==Modal::victory) {draw_victory();return;}
        if(modal==Modal::current_statistics||modal==Modal::historical_statistics||modal==Modal::game_history) {draw_statistics();return;}
        if(modal==Modal::edit_rules) {draw_rule_editor();return;}
        if(modal==Modal::new_game) {
            const auto result=setup.draw(ui,canvas);
            if(result==retro::NewGameScreen::Result::cancel) cancel_setup();
            else if(result==retro::NewGameScreen::Result::start) {
                auto game=setup.create_game();appearance=setup.draft().appearance();
                controller.replace_game(std::move(game));started=true;clear_presentation("New game");reset_save_tracking();
                try {setup.remember();}catch(const std::exception& e){notice=std::string("Game started; lineup not saved: ")+e.what();show(Modal::notice);}
            }
            return;
        }
        if(modal==Modal::profiles) {
            if(setup.draw(ui,canvas)==retro::NewGameScreen::Result::cancel) close();
            return;
        }
        if(modal==Modal::trade_response||modal==Modal::trade_receipt||(modal==Modal::transaction&&controller.open_transaction()==TransactionKind::trade)) {
            draw_trade();return;
        }
        if(modal==Modal::transaction&&finance_screen()&&controller.open_transaction()) {
            draw_funding_dialog(*controller.open_transaction());return;
        }
        const float w=static_cast<float>(canvas.width),h=static_cast<float>(canvas.height);
        const auto area=retro::board_layout(canvas).interior;
        const SDL_FRect r=(modal==Modal::portfolio||modal==Modal::help||modal==Modal::current_rules||modal==Modal::cheating_help)?
            SDL_FRect{area.x+6,area.y+6,area.w-12,area.h-12}:SDL_FRect{(w-552)/2,(h-390)/2,552,390};
        const float x=r.x+20,y=r.y+48;
        std::string title;
        switch(modal) {
        case Modal::display:title="Display";break;case Modal::sound:title="Sound";break;
        case Modal::animation:title="Animations";break;case Modal::pacing:title="Gameplay pacing";break;
        case Modal::shortcuts:title="Keyboard shortcuts";break;case Modal::help:title="Controls";break;
        case Modal::about:title="About";break;case Modal::notice:title="Notice";break;
        case Modal::purchase_warning:return;
        case Modal::portfolio:title="Player portfolio";break;
        case Modal::current_rules:title="Current game rules";break;
        case Modal::advanced:title="Advanced Game Controls";break;
        case Modal::ai_configuration:title="AI configuration";break;
        case Modal::cheating_help:title="Rent evasion and detection";break;
        case Modal::resign:title="Resign current player";break;
        case Modal::edit_rules:return;
        case Modal::transaction:title="Transaction window";break;
        case Modal::profiles:return;
        case Modal::substitution:title="Controller substitution";break;
        case Modal::trade_response:case Modal::trade_receipt:return;
        case Modal::victory:case Modal::current_statistics:case Modal::historical_statistics:case Modal::game_history:return;
        case Modal::new_game:return;
        case Modal::startup:case Modal::save_browser:case Modal::save_confirm:case Modal::unsaved:case Modal::none:return;
        }
        ui.dialog(r,title);
        if(modal==Modal::advanced) {draw_advanced(r);return;}
        if(modal==Modal::resign) {
            if(!can_resign()) {close();return;}
            const auto actor=*controller.game().current_player();
            ui.text(x,y,controller.game().player(actor).setup.name+" will leave the game.");
            ui.text(x,y+30,"Cash, deeds and buildings will return to the bank.");
            ui.text(x,y+50,"Configured bankruptcy auctions will be honored.");
            if(ui.button("resign-confirm",{x,y+100,252,28},"Confirm resignation")) {
                try {controller.resign(actor,true);dirty=true;auto_due=true;add_log("Player resigned.");close();}
                catch(const std::exception& e) {notice=e.what();show(Modal::notice);}
                return;
            }
        } else if(modal==Modal::ai_configuration) {
            std::vector<std::string> lines;
            for(const auto& p:controller.game().players()) {
                if(p.setup.controller==ControllerKind::human) continue;
                const std::array<std::string,3> levels{"Easy","Normal","Hard"};
                lines.push_back(p.setup.name+" : "+(p.setup.controller==ControllerKind::random_ai?"Random":p.setup.personality_id.value_or("Predefined"))+
                    " / "+(p.personality?levels.at(static_cast<std::size_t>(p.personality->difficulty)):"Unknown")+(p.active?"":" (out)"));
            }
            if(lines.empty()) lines.push_back("No computer players.");
            lines.push_back("");lines.push_back("Advanced policy editing requires authorization at setup.");
            ui.scroll_panel("ai-configuration",{x,y,512,210},retro::wrap_lines(lines,512),help_offset);
            if(ui.button("ai-advanced",{x,y+220,512,28},"Advanced Game Controls",controller.game().advanced_controls_enabled()&&controller.game().phase()!=TurnPhase::finished)) {request_advanced_editor();return;}
        } else if(modal==Modal::cheating_help) {
            auto lines=retro::rent_evasion_help(controller.game().rules().max_cheat_attempts);
            lines.insert(lines.begin(),"");
            lines.insert(lines.begin(),controller.game().rules().cheating_enabled?"Rent evasion is enabled for this game.":"Rent evasion is disabled for this game.");
            const SDL_FRect body{r.x+14,r.y+32,r.w-28,r.h-82};
            ui.scroll_panel("cheating-help",body,retro::wrap_lines(lines,body.w),help_offset);
        } else if(modal==Modal::substitution) {
            std::vector<PlayerId> ids;std::vector<std::string> names;
            for(const auto& p:controller.game().players()) if(p.active) {
                ids.push_back(p.id);names.push_back(p.setup.name+(p.setup.controller==ControllerKind::human?" (Human)":" (AI)"));
            }
            if(ids.empty()) {close();return;}
            (void)ui.cycle("substitute-seat",{x,y,512,28},names,substitute_seat);
            const auto id=ids.at(substitute_seat);
            const bool to_ai=controller.game().player(id).setup.controller==ControllerKind::human;
            ui.text(x,y+42,to_ai?"Replace with random AI":"Replace with human control");
            if(to_ai) (void)ui.cycle("substitute-level",{x,y+66,512,28},{"Easy","Normal","Hard"},substitute_difficulty);
            ui.text(x,y+112,"Cash, deeds, cards and remaining attempts stay unchanged.");
            ui.text(x,y+132,"Changes take effect before a roll.");
            ui.text(x,y+152,"Mixed-control seats are excluded from aggregate history.");
            if(pending_substitution) ui.text(x,y+180,"A substitution is already queued.");
            if(ui.button("substitute-apply",{x,y+214,252,28},"Apply / queue",!pending_substitution&&controller.game().phase()!=TurnPhase::finished)) {
                if(!to_ai && controller.game().rules().cheating_enabled &&
                    std::any_of(controller.game().players().begin(),controller.game().players().end(),
                        [](const auto& p){return p.active&&p.setup.controller==ControllerKind::human;}))
                    substitute_status="Rent evasion allows only one human player.";
                else {
                    pending_substitution=Substitution{id,to_ai?ControllerKind::random_ai:ControllerKind::human,
                        static_cast<AiDifficulty>(substitute_difficulty)};
                    close();apply_pending_substitution();
                    if(pending_substitution) add_log("Controller substitution queued for next pre-roll boundary.");
                    return;
                }
            }
            if(ui.button("substitute-cancel-request",{x+260,y+214,252,28},"Cancel queued change",pending_substitution.has_value()))
                pending_substitution.reset();
            ui.text(x,y+260,substitute_status,ui.colors().accent);
            if(ui.button("substitute-close",{x,r.y+r.h-40,512,28},"Close")) close();
            return;
        }
        if(modal==Modal::transaction) {
            const auto kind=controller.open_transaction();
            if(!kind) {close();return;}
            const auto actors=controller.transaction_actors(*kind);
            if(actors.empty()) {close();return;}
            transaction_actor=std::min(transaction_actor,actors.size()-1);
            std::vector<std::string> names;
            for(auto id:actors) names.push_back(controller.game().player(id).setup.name);
            if(ui.cycle("transaction-seat",{x,y,512,26},names,transaction_actor,names.size()>1)) {
                reset_financial_deeds(actors[transaction_actor]);reset_trade_draft();
            }
            const auto actor=actors[transaction_actor];
            ui.text(x,y+34,"Cash: "+controller.game().board().currency()+std::to_string(controller.game().player(actor).cash));
            if(*kind==TransactionKind::trade) {
                return; // dispatched by draw_trade before this generic modal
            } else {
                const auto& game=controller.game();
                const bool construction=*kind==TransactionKind::construction;
                const bool funding=!transaction_boundary(game.phase());
                const auto first=construction?D::build:D::debt_mortgage;
                const auto second=construction?D::debt_sell:D::redeem;
                const auto choose_mode=[&](D mode) {
                    financial_mode=mode;financial_status.clear();
                };
                if(ui.button("financial-first",{x,y+56,253,26},construction?"Buy Houses / Hotels":"Mortgage",!funding||!construction)) choose_mode(first);
                if(ui.button("financial-second",{x+259,y+56,253,26},construction?"Sell Houses / Hotels":"Unmortgage",!funding||construction)) choose_mode(second);
                if(financial_mode) {
                    const auto chosen=*financial_mode==first?x:x+259;
                    ui.outline({chosen,y+56,253,26},ui.colors().accent);
                }
                const auto inventory=[](const auto& available){return available?std::to_string(*available):std::string("Unlimited");};
                const std::string bank="Bank: "+inventory(game.bank().houses_available)+" houses / "+inventory(game.bank().hotels_available)+" hotels";
                ui.text(x,y+88,bank);
                std::vector<std::string> items;
                std::vector<bool> legal;
                for(std::size_t i=0;i<financial_deeds.size();++i) {
                    const auto id=financial_deeds[i];
                    const auto& prop=game.property(id);
                    std::string label=std::string(1,property_key(i))+"  "+game.board().by_id(id).name;
                    if(prop.mortgage_principal) label+=" [M]";
                    else if(!prop.development_costs.empty())
                        label+=prop.development_costs.size()==static_cast<std::size_t>(game.rules().houses_before_hotel)+1?" [Hotel]":" ["+std::to_string(prop.development_costs.size())+"H]";
                    const bool allowed=financial_mode&&!controller.transaction_error(actor,{*financial_mode,id});
                    if(allowed) {
                        if(*financial_mode==D::build) label+=" -"+game.board().currency()+std::to_string(game.preview_build(actor,id).charge);
                        if(*financial_mode==D::debt_sell) label+=" +"+game.board().currency()+std::to_string(game.preview_sell(actor,id).refund_paid);
                        if(*financial_mode==D::debt_mortgage) label+=" +"+game.board().currency()+std::to_string(game.board().by_id(id).deed->mortgage_value);
                        if(*financial_mode==D::redeem) label+=" -"+game.board().currency()+std::to_string(*prop.mortgage_principal+prop.mortgage_interest_due);
                    }
                    items.push_back(label);legal.push_back(allowed);
                }
                bool activate=false;
                (void)ui.list("transaction-actions",{x,y+103,512,136},items,transaction_selection,transaction_offset,&activate,&legal);
                if((ui.button("transaction-apply",{x,y+242,220,26},"Apply selected",financial_mode.has_value()&&!items.empty())||activate)&&!items.empty())
                    apply_financial(transaction_selection);
                const auto status=financial_status.empty()?(financial_mode?(items.empty()?(construction?"No eligible property sets":"No owned properties"):"Press property key or choose a row"):"Select an operation first"):financial_status;
                retro::fit_text(ui,{x+226,y+239,286,32},status,ui.colors().ink);
            }
        } else if(modal==Modal::current_rules) {
            const auto lines=retro::current_rule_overview(controller.game().rules());
            const SDL_FRect body{r.x+14,r.y+32,r.w-28,r.h-82};
            ui.scroll_panel("current-rules",body,retro::wrap_lines(lines,body.w),help_offset);
            if(ui.button("edit-current-rules",{r.x+20,r.y+r.h-43,std::min(390.0F,r.w-150),30},
                pending_rule_editor?"Cancel queued rule editing":controller.can_edit_rules()?"Edit current rules":"Edit at next pre-roll",
                controller.game().phase()!=TurnPhase::finished)) {request_rule_editor();return;}
        } else if(modal==Modal::portfolio && portfolio_player) {
            std::vector<std::string> names;std::size_t seat=0;
            const auto& players=controller.game().players();
            for(std::size_t i=0;i<players.size();++i) {
                names.push_back(players[i].setup.name);
                if(players[i].id==*portfolio_player) seat=i;
            }
            if(ui.cycle("portfolio-player",{r.x+8,r.y+28,r.w-16,26},names,seat)) {
                portfolio_player=players.at(seat).id;portfolio_offset=0;
            }
            const auto pending=controller.pending_go_credit();
            const auto lines=retro::portfolio_details(controller.game(),*portfolio_player,
                pending&&pending->player==*portfolio_player?pending->amount:0);
            const SDL_FRect scroll{r.x+8,r.y+58,r.w-16,r.h-108};
            ui.scroll_panel("portfolio",scroll,retro::wrap_lines(lines,scroll.w),portfolio_offset);
        } else if(modal==Modal::display) {
            ui.text(x,y,"Interface scale (%)");
            (void)ui.numeric("scale",{x,y+20,170,28},settings.scale,75,125,5);
            (void)ui.checkbox("pin",{x,y+66,400,24},"Always show menu bar",settings.pinned_menu);
            if(ui.button("fullscreen",{x,y+104,240,30},settings.fullscreen?"Leave fullscreen":"Enter fullscreen")) set_fullscreen();
            ui.text(x,y+155,"Minimum window: 1024 x 768");
            ui.text(x,y+175,"Automatically adapts to widescreen and 4:3.");
            ui.text(x,y+195,"Window geometry and display settings are remembered.");
        } else if(modal==Modal::sound) {
            (void)ui.checkbox("sound",{x,y,490,24},"Enable sound effects",settings.gameplay.sound);
            int volume=static_cast<int>(settings.gameplay.volume);
            ui.text(x,y+31,"Master volume (%)");
            if(ui.numeric("volume",{x+200,y+27,116,28},volume,0,100,5)) settings.gameplay.volume=static_cast<unsigned>(volume);
            for(std::size_t i=0;i<retro::cue_names.size();++i) {
                const auto mask=1U<<static_cast<unsigned>(i);
                bool enabled=(settings.gameplay.sound_mask&mask)!=0;
                const float col=static_cast<float>(i/6U),row=static_cast<float>(i%6U);
                if(ui.checkbox("sound-category-"+std::to_string(i),{x+col*254,y+66+row*31,248,27},retro::cue_names[i],enabled))
                    settings.gameplay.sound_mask=enabled?settings.gameplay.sound_mask|mask:settings.gameplay.sound_mask&~mask;
            }
        } else if(modal==Modal::animation) {
            (void)ui.checkbox("animations",{x,y,480,24},"Animate token movement",settings.gameplay.animations);
            (void)ui.checkbox("dice-animation",{x,y+40,480,24},"Animate dice roll",settings.gameplay.dice_animation);
            (void)ui.checkbox("financial-animation",{x,y+80,480,24},"Animate cash payments",settings.gameplay.financial_animation);
            ui.text(x,y+124,"Human card reading requires acknowledgment.",retro::muted);
        } else if(modal==Modal::pacing) {
            const std::vector<std::string> speeds{"Very fast","Fast","Normal","Slow","Very slow"};
            auto speed=static_cast<std::size_t>(settings.gameplay.speed);
            ui.text(x,y,"Token movement speed");
            if(ui.dropdown("speed",{x,y+24,248,30},speeds,speed)) settings.gameplay.speed=static_cast<Speed>(speed);
            ui.text(x,y+70,"Auction bid delay (ms; 0 = instant)");
            int auction_delay=static_cast<int>(settings.gameplay.auction_delay_ms);
            if(ui.numeric("auction-delay",{x,y+90,248,30},auction_delay,0,5000,250)) settings.gameplay.auction_delay_ms=static_cast<unsigned>(auction_delay);
            ui.text(x,y+140,"AI decision delay (ms; 0 = instant)");
            int ai_delay=static_cast<int>(settings.gameplay.ai_delay_ms);
            if(ui.numeric("ai-delay",{x,y+162,248,30},ai_delay,0,5000,250)) settings.gameplay.ai_delay_ms=static_cast<unsigned>(ai_delay);
            bool fast=controller.fast_mode();
            if(ui.checkbox("fast-mode",{x,y+204,490,24},"Fast Mode (continuous AI play)",fast)) toggle_fast_mode();
            ui.text(x,y+236,"Temporarily overrides animations, sound and delays.",retro::muted);
        } else if(modal==Modal::shortcuts) {
            std::vector<std::string> rows;
            for(std::size_t i=0;i<retro::command_count;++i)
                rows.push_back(std::string(retro::command_name(static_cast<Command>(i)))+" : "+retro::chord_name(settings.shortcuts[i]));
            (void)ui.list("shortcut-list",{x,y,512,184},rows,shortcut_index,shortcut_offset);
            if(ui.button("rebind",{x,y+194,190,30},capture?"Press new shortcut":"Change shortcut")) {capture=true;binding_status="Press a key or key combination";}
            if(ui.button("defaults",{x+204,y+194,216,30},"Restore defaults")) {
                settings.shortcuts=retro::default_shortcuts();capture=false;binding_status="Default shortcuts restored";
            }
            ui.text(x,y+245,binding_status,retro::accent,62);
        } else if(modal==Modal::help) {
            std::vector<std::string> hints;
            const auto row=[&](std::string key,std::string description) {
                if(key.size()<20) key.resize(20,' ');
                hints.push_back(key+description);
            };
            hints.push_back("NAVIGATION");
            hints.push_back("");
            row("Tab / Shift+Tab","Move focus");row("Enter","Activate focused control");
            row("Up / Down","Select list item");row("Mouse","Select and click controls");
            row("Alt / top edge","Reveal menu");row("Escape","Close dialog/menu first; otherwise leave fullscreen");
            hints.push_back("");hints.push_back("GAMEPLAY");hints.push_back("");
            row("B / M / T","Buy or sell houses / mortgage / trade");
            row("Y / N","Accept or decline a presented decision");
            row("Jail: R / P / C","Roll doubles / pay fine / use release card");
            row("Tax: F / P","Fixed amount / percentage");
            row("Auction: B / P","Minimum bid / pass");
            row("Property: A-Z,1,2","Apply selected transaction to the assigned deed");
            hints.push_back("");hints.push_back("CONFIGURABLE SHORTCUTS");hints.push_back("");
            for(std::size_t i=0;i<retro::command_count;++i)
                row(retro::chord_name(settings.shortcuts[i]),std::string(retro::command_name(static_cast<Command>(i))));
            const SDL_FRect body{r.x+14,r.y+32,r.w-28,r.h-82};
            ui.scroll_panel("help-text",body,retro::wrap_lines(hints,body.w),help_offset);
        } else if(modal==Modal::about) {
            ui.text(x,y,"MONOPOLY - independent C++ game");
            ui.text(x,y+24,"SDL3 retro interface toolkit");
            ui.text(x,y+48,"Phase 5 - graphical integration.");
        } else {
            const SDL_FRect body{r.x+14,r.y+32,r.w-28,r.h-100};
            ui.scroll_panel("notice-text",body,retro::wrap_lines({notice},body.w),help_offset);
            if(recovery_mode&&ui.button("recovery-save",{x,r.y+r.h-43,130,30},"Save As")) {
                request_file(FileAction::save_as);return;
            }
        }
        if(ui.button("close-dialog",{r.x+r.w-120,r.y+r.h-43,100,30},"Close")) {if(!started) return_from_files();else close();}
        controller.set_preferences(settings.gameplay);
        effects.configure(controller.effective_preferences());
    }
    void draw_card_acknowledgment() {
        if(!controller.waiting_for_card_ack()||!card_view) return;
        const auto card=retro::card_layout(retro::board_layout(canvas).interior);
        ui.set_palette(card_view->deck==DeckKind::chance?retro::PaletteMode::chance_card:retro::PaletteMode::chest_card);
        ui.fill(card.dialog,ui.colors().surface);ui.outline(card.dialog,ui.colors().accent);
        const auto header=retro::card_color(card_view->deck);
        ui.fill(card.header,header);
        retro::fit_text(ui,card.header,card_view->deck==DeckKind::chance?"CHANCE":"COMMUNITY CHEST",{14,24,29,255},true);
        retro::fit_text(ui,card.player,card_view->player,ui.colors().ink,true);
        ui.fill(card.art,ui.colors().surface);
        const SDL_FRect picture{card.art.x+7,card.art.y+7,card.art.w-14,card.art.h-14};
        retro::draw_board_art(ui,picture,card_view->deck==DeckKind::chance?retro::BoardArt::chance:retro::BoardArt::chest);
        auto display=card_view->text;
        for(auto& ch:display) if(ch=='\n'||ch=='\r'||ch=='\t') ch=' ';
        ui.fill(card.body,ui.colors().control);ui.outline(card.body);
        if(!retro::fit_card_text(ui,card.body,display,ui.colors().ink))
            ui.scroll_panel("drawn-card",card.body,retro::wrap_lines({display},card.body.w),card_offset,true);
        if(ui.button("acknowledge-card",card.acknowledge,"Continue (Space)")) {
            if(controller.acknowledge_card()) card_view.reset();
        }
        ui.set_palette(retro::PaletteMode::dark);
    }
    void draw_rent_decision() {
        const auto& pending=controller.game().pending_rent_decision();
        if(!pending) return;
        const auto& game=controller.game();
        const auto& debt=pending->obligation;
        const auto area=retro::board_layout(canvas).interior;
        const float w=std::min(470.0F,area.w-16),h=std::min(214.0F,area.h-16);
        const SDL_FRect r{area.x+(area.w-w)/2,area.y+(area.h-h)/2,w,h};
        ui.set_palette(retro::PaletteMode::light_center);
        ui.dialog(r,"RENT PAYMENT");
        const float x=r.x+8,width=r.w-16;
        retro::fit_text(ui,{x,r.y+31,width,22},"Rent owed to "+game.player(*debt.recipient).setup.name,ui.colors().ink,true);
        retro::fit_text(ui,{x,r.y+56,width,31},game.board().currency()+std::to_string(debt.amount),ui.colors().accent,true);
        retro::fit_text(ui,{x,r.y+90,width,22},"Attempts remaining: "+std::to_string(game.player(debt.payer).advanced.cheats_left)+
            " of "+std::to_string(game.rules().max_cheat_attempts),ui.colors().ink,true);
        const auto seconds=(rent_decision_deadline_ms-pending->elapsed_ms+999U)/1000U;
        retro::fit_text(ui,{x,r.y+116,width,27},"Rent paid automatically in "+std::to_string(seconds)+" s",ui.colors().ink,true);
        if(ui.button("rent-pay",{x,r.y+r.h-64,width,26},"Pay rent (Space)")) (void)submit_kind(D::resolve_owned);
        if(ui.button("rent-evade",{x,r.y+r.h-32,width,26},"Attempt to cheat (C)")) (void)submit_kind(D::attempt_rent_cheat);
        ui.set_palette(retro::PaletteMode::dark);
    }
    void draw_rent_evasion_result() {
        if(!rent_evasion_result) return;
        const auto result=*rent_evasion_result;
        const auto area=retro::board_layout(canvas).interior;
        const float w=std::min(470.0F,area.w-16),h=std::min(190.0F,area.h-16);
        const SDL_FRect r{area.x+(area.w-w)/2,area.y+(area.h-h)/2,w,h};
        const float x=r.x+8,width=r.w-16;
        const auto amount=controller.game().board().currency()+std::to_string(result.amount);
        ui.set_palette(retro::PaletteMode::light_center);
        ui.dialog(r,"RENT EVASION RESULT");
        const SDL_Color status=result.caught?SDL_Color{139,42,48,255}:SDL_Color{29,101,65,255};
        retro::fit_text(ui,{x,r.y+32,width,31},result.caught?"CAUGHT":"SUCCESSFUL",status,true);
        retro::fit_text(ui,{x,r.y+69,width,25},result.caught?"Your opponent detected the attempt.":"You evaded "+amount+" in rent.",ui.colors().ink,true);
        if(result.caught) {
            retro::fit_text(ui,{x,r.y+96,width,25},result.unpaid?"Rent due: "+amount:"Rent paid: "+amount,ui.colors().ink,true);
            if(result.unpaid)
                retro::fit_text(ui,{x,r.y+121,width,22},"Raise cash after continuing.",ui.colors().muted,true);
        }
        if(ui.button("rent-result-ok",{x,r.y+r.h-36,width,28},"OK (Space)")) {
            rent_evasion_result.reset();ui.reset_focus();
        }
        ui.set_palette(retro::PaletteMode::dark);
    }
    void draw(const SDL_Event* event=nullptr,bool present=true) {
        ui.begin(event);ui.clear();
        ui.interactive((recovery_mode||(!rent_evasion_result && !controller.game().pending_rent_decision() && !controller.waiting_for_card_ack())) && modal==Modal::none && !open_menu && !finance_screen() && !(event && event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.y<30));
        if(modal==Modal::new_game) {
            const bool uk=setup.draft().lineup.board==1;
            if(!setup_preview||(setup_preview->board().profile_id()=="uk-classic")!=uk)
                setup_preview.emplace(uk?make_uk_board():make_us_board(),SetupRules{},
                    std::vector<PlayerSetup>{{"Preview 1",ControllerKind::human,{}},{"Preview 2",ControllerKind::human,{}}},42);
            (void)retro::draw_board(ui,retro::board_layout(canvas),*setup_preview,std::nullopt);
        } else draw_main();
        if(!recovery_mode&&rent_evasion_result) {
            ui.interactive(true);draw_rent_evasion_result();
        } else if(!recovery_mode&&controller.game().pending_rent_decision()) {
            ui.interactive(true);draw_rent_decision();
        } else if(!recovery_mode&&controller.waiting_for_card_ack()) {
            ui.interactive(true);draw_card_acknowledgment();
        } else {
            ui.interactive(modal==Modal::none);draw_menu();
            ui.interactive(true);if(modal==Modal::none&&!open_menu&&finance_screen()) draw_finance_screen();
            draw_modal();
        }
        if(!ui.help().empty()) {const float y=static_cast<float>(canvas.height)-15;ui.fill({0,y,static_cast<float>(canvas.width),15},retro::background);ui.text(8,y+2,ui.help(),retro::muted,(canvas.width-16)/8);}
        ui.end();
        if(present) require(SDL_RenderPresent(renderer));
    }
};
void check(bool condition,const char* failure) {
    if(!condition) throw std::runtime_error(failure);
}
void toolkit_smoke(Shell& shell) {
    auto& ui=shell.ui;
    const auto frame=[&](const SDL_Event* e,auto operation) {
        ui.begin(e);ui.clear();operation();ui.end();
    };
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=20;click.button.y=20;
    bool checked=false;
    frame(&click,[&] {check(ui.checkbox("test-check",{10,10,120,24},"Check",checked),"Checkbox mouse input");});
    check(checked,"Checkbox state not changed");
    SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;key.key.key=SDLK_RETURN;
    frame(&key,[&] {check(ui.checkbox("test-check",{10,10,120,24},"Check",checked),"Checkbox keyboard input");});
    check(!checked,"Checkbox keyboard state not changed");
    key.key.repeat=true;
    frame(&key,[&] {check(!ui.checkbox("test-check",{10,10,120,24},"Check",checked),"Repeated key activated control");});
    key.key.repeat=false;

    // Exercise the same editor through real toolkit events and the shell's
    // keyboard routing, including repeat (ordinary buttons must not repeat).
    ui.reset_focus();
    std::string name="Player 1", other="Player 2";
    const auto edit_frame=[&](const SDL_Event* e=nullptr) {
        frame(e,[&] {
            (void)ui.entry("text-a",{10,10,86,24},name,24);
            (void)ui.entry("text-b",{10,40,86,24},other,24);
        });
    };
    edit_frame();
    const auto press=[&](SDL_Keycode code,SDL_Keymod mod=0,bool repeat=false) {
        SDL_Event event{};event.type=SDL_EVENT_KEY_DOWN;event.key.key=code;event.key.mod=mod;event.key.repeat=repeat;
        check(!shell.keyboard(event.key),"Shell intercepted text editing key");
        edit_frame(&event);
    };
    const auto type=[&](const char* value) {
        SDL_Event event{};event.type=SDL_EVENT_TEXT_INPUT;event.text.text=value;edit_frame(&event);
    };
    const auto mouse=[&](Uint32 kind,float x,float y,Uint8 clicks=1) {
        SDL_Event event{};event.type=kind;
        if(kind==SDL_EVENT_MOUSE_MOTION) {event.motion.x=x;event.motion.y=y;event.motion.state=SDL_BUTTON_LMASK;}
        else {event.button.x=x;event.button.y=y;event.button.button=SDL_BUTTON_LEFT;event.button.clicks=clicks;}
        edit_frame(&event);
    };
    edit_frame();press(SDLK_END);press(SDLK_BACKSPACE);press(SDLK_BACKSPACE,0,true);
    check(name=="Player","Held Backspace did not delete repeatedly");
    press(SDLK_HOME);press(SDLK_DELETE);press(SDLK_DELETE,0,true);
    check(name=="ayer","Held Delete failed");
    press(SDLK_RIGHT);type("X");check(name=="aXyer","Insertion at caret failed");
    press(SDLK_LEFT,SDL_KMOD_SHIFT);type("B");check(name=="aByer","Keyboard selection replacement failed");
    press(SDLK_A,SDL_KMOD_CTRL);check(name=="aByer","Select All erased text");
    press(SDLK_C,SDL_KMOD_CTRL);press(SDLK_END);press(SDLK_V,SDL_KMOD_CTRL);
    check(name=="aByeraByer","Clipboard copy/paste failed");
    press(SDLK_HOME);
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,17,20);
    mouse(SDL_EVENT_MOUSE_MOTION,41,20);
    mouse(SDL_EVENT_MOUSE_BUTTON_UP,41,20);
    press(SDLK_X,SDL_KMOD_CTRL);check(name=="eraByer","Mouse selection/cut failed");
    press(SDLK_V,SDL_KMOD_CTRL);check(name=="aByeraByer","Cut clipboard paste failed");
    press(SDLK_A,SDL_KMOD_CTRL);type("Alice Bob");
    press(SDLK_HOME);
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,25,20,2);
    mouse(SDL_EVENT_MOUSE_BUTTON_UP,25,20,2);
    type("Eve");check(name=="Eve Bob","Double-click word selection failed");
    press(SDLK_A,SDL_KMOD_CTRL);type("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    check(name=="ABCDEFGHIJKLMNOPQRSTUVWX","Maximum length not enforced");
    press(SDLK_HOME);press(SDLK_RIGHT);press(SDLK_DELETE);
    check(name=="ACDEFGHIJKLMNOPQRSTUVWX","Scrolled field caret navigation failed");
    mouse(SDL_EVENT_MOUSE_BUTTON_DOWN,25,50);mouse(SDL_EVENT_MOUSE_BUTTON_UP,25,50);
    press(SDLK_A,SDL_KMOD_CTRL);type("Bob");
    check(other=="Bob"&&name=="ACDEFGHIJKLMNOPQRSTUVWX","Selection leaked between fields");
    // A programmatic replacement (rule restore, switching rule row) resets the caret safely.
    other="Q";edit_frame();press(SDLK_END);type("Z");check(other=="QZ","External text replacement retained stale cursor");
    ui.reset_focus();

    int number=100;
    click.button.x=60;
    const auto numeric_frame=[&](const SDL_Event* e){
        frame(e,[&] {(void)ui.numeric("number",{10,10,140,28},number,75,125,5);});
    };
    numeric_frame(&click);
    key.key.key=SDLK_A;key.key.mod=SDL_KMOD_CTRL;numeric_frame(&key);
    SDL_Event input{};input.type=SDL_EVENT_TEXT_INPUT;input.text.text="110";numeric_frame(&input);
    key.key.key=SDLK_RETURN;key.key.mod=0;numeric_frame(&key);
    check(number==110,"Numeric direct entry failed");
    click.button.x=20;
    std::size_t selected=0;
    const std::vector<std::string> choices{"One","Two","Three"};
    frame(&click,[&] {(void)ui.dropdown("test-dropdown",{10,10,140,28},choices,selected);});
    click.button.y=68;
    frame(&click,[&] {check(ui.dropdown("test-dropdown",{10,10,140,28},choices,selected),"Dropdown mouse selection");});
    check(selected==1,"Incorrect dropdown selection");
    // Controls both before and after the dropdown must not intercept its
    // expanded rows, and later drawing must not overpaint the popup.
    const auto overlapped=[&] {
        check(!ui.button("under-before",{10,38,140,66},"Under before"),"Earlier control intercepted dropdown");
        (void)ui.dropdown("test-dropdown",{10,10,140,28},choices,selected);
        check(!ui.button("under-after",{10,38,140,66},"Under after"),"Later control intercepted dropdown");
        ui.fill({10,38,140,66},{255,0,255,255});
    };
    click.button.y=20;frame(&click,overlapped);
    {
        std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface(
            SDL_RenderReadPixels(shell.renderer,nullptr),SDL_DestroySurface);
        require(surface!=nullptr);
        Uint8 red{},green{},blue{},alpha{};
        const int px=static_cast<int>(120.0F*static_cast<float>(surface->w)/static_cast<float>(shell.canvas.width));
        const int py=static_cast<int>(45.0F*static_cast<float>(surface->h)/static_cast<float>(shell.canvas.height));
        require(SDL_ReadSurfacePixel(surface.get(),px,py,&red,&green,&blue,&alpha));
        check(red==retro::panel.r&&green==retro::panel.g&&blue==retro::panel.b,"Dropdown popup was overpainted");
    }
    click.button.y=45;frame(&click,overlapped);
    check(selected==0,"Overlapping dropdown row was not selected");
    std::size_t offset=0;
    key.key.key=SDLK_TAB;
    frame(nullptr,[&] {(void)ui.button("one",{10,10,140,28},"One");(void)ui.button("two",{10,42,140,28},"Two");});
    frame(&key,[&] {(void)ui.button("one",{10,10,140,28},"One");(void)ui.button("two",{10,42,140,28},"Two");});
    check(ui.has_focus("two"),"Tab focus traversal");
    key.key.key=SDLK_RETURN;
    frame(&key,[&] {check(!ui.button("one",{10,10,140,28},"One"),"Wrong button activated");
        check(ui.button("two",{10,42,140,28},"Two"),"Focused button not activated");});
    key.key.key=SDLK_END;
    click.button.y=20;
    frame(&click,[&] {(void)ui.list("list",{10,10,140,48},choices,selected,offset);});
    frame(&key,[&] {(void)ui.list("list",{10,10,140,48},choices,selected,offset);});
    check(selected==2 && offset==1,"List selection / scrolling failed");
    const auto four_three=retro::logical_canvas(1024,768,100);
    const auto widescreen=retro::logical_canvas(1920,1080,100);
    const auto large=retro::logical_canvas(1024,768,125);
    check(four_three.width==800&&four_three.height==600&&widescreen.width>widescreen.height&&
        large.width>=640&&large.height>=480,"Responsive logical geometry failed");

    Settings saved;saved.x=140;saved.y=80;saved.positioned=true;saved.width=1440;saved.height=900;
    saved.fullscreen=true;saved.maximized=true;saved.pinned_menu=true;saved.scale=115;saved.autosave=false;
    saved.gameplay.speed=Speed::slow;saved.gameplay.sound=false;saved.gameplay.animations=false;saved.gameplay.auction_delay_ms=0;saved.gameplay.dice_animation=false;saved.gameplay.financial_animation=false;saved.gameplay.ai_delay_ms=1250;saved.gameplay.volume=40;saved.gameplay.sound_mask=7;
    check(!saved.bind(Command::help,saved.shortcuts[static_cast<std::size_t>(Command::save)]),"Duplicate shortcut accepted");
    check(saved.bind(Command::help,{SDLK_F2,0}),"Valid shortcut rejected");
    const auto dir=std::filesystem::temp_directory_path()/("monopoly-ui-"+std::to_string(SDL_GetPerformanceCounter()));
    check(std::filesystem::create_directory(dir),"Cannot create temporary test directory");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);}} cleanup{dir};
    const auto file=dir/"interface.cfg";
    check(retro::save_settings(file,saved),"Settings save failed");
    const auto restored=retro::load_settings(file);
    check(restored.x==140&&restored.y==80&&restored.positioned&&restored.width==1440&&restored.height==900&&
        restored.fullscreen&&restored.maximized&&restored.pinned_menu&&!restored.autosave&&restored.scale==115&&restored.shortcuts==saved.shortcuts&&
        restored.gameplay.speed==Speed::slow&&!restored.gameplay.sound&&!restored.gameplay.animations&&restored.gameplay.auction_delay_ms==0&&!restored.gameplay.dice_animation&&!restored.gameplay.financial_animation&&restored.gameplay.ai_delay_ms==1250&&restored.gameplay.volume==40&&restored.gameplay.sound_mask==7,"Settings roundtrip failed");
    saved.scale=95;saved.maximized=false;check(retro::save_settings(file,saved),"Settings replacement failed");
    check(retro::load_settings(file).scale==95&&!retro::load_settings(file).maximized,"Settings replacement not persisted");
    const auto legacy=dir/"legacy.cfg";
    {std::ofstream output(legacy);output<<"width=1440\nheight=900\n";}
    check(!retro::load_settings(legacy).maximized,"Older settings unexpectedly maximize");
    Settings modes;
    check(modes.remember_window_mode(0)&&!modes.maximized,"Normal window mode not recognized");
    check(!modes.remember_window_mode(SDL_WINDOW_MAXIMIZED)&&modes.maximized,"Maximized mode not retained");
    check(!modes.remember_window_mode(SDL_WINDOW_MINIMIZED)&&modes.maximized,"Minimizing lost maximized mode");
    check(!modes.remember_window_mode(SDL_WINDOW_FULLSCREEN)&&modes.maximized,"Fullscreen lost maximized mode");
    modes.fullscreen=true;
    check(!modes.remember_window_mode(0)&&modes.maximized,"Pending fullscreen lost maximized mode");
    modes.fullscreen=false;
    check(modes.remember_window_mode(0)&&!modes.maximized,"Restoring normal window did not clear maximized mode");

    shell.close();shell.command(Command::menu);
    check(shell.open_menu==0,"Alt menu reveal failed");
    key.key.key=SDLK_RIGHT;
    check(shell.keyboard(key.key)&&shell.open_menu==1,"Keyboard menu navigation failed");
    key.key.key=SDLK_ESCAPE;
    check(shell.keyboard(key.key)&&!shell.open_menu,"Escape failed to dismiss menu");
    shell.show(Modal::shortcuts);shell.shortcut_index=static_cast<std::size_t>(Command::help);shell.capture=true;
    key.key.key=SDLK_F2;
    check(shell.keyboard(key.key)&&!shell.capture,"Shortcut capture failed");
    shell.close();
    check(shell.keyboard(key.key)&&shell.modal==Modal::help,"Remapped shortcut not routed");
    shell.close();shell.command(Command::pause);check(shell.controller.paused()||shell.controller.pause_pending(),"Pause shortcut failed");
    shell.command(Command::pause);check(!shell.controller.paused()&&!shell.controller.pause_pending(),"Resume shortcut failed");
}

void center_palette_smoke(Shell& shell) {
    shell.restart();
    const bool pinned=shell.settings.pinned_menu;
    shell.settings.pinned_menu=true;
    shell.tick(0);
    shell.draw(nullptr,false);
    const auto layout=retro::board_layout(shell.canvas);
    const auto capture=[&] {
        std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface(
            SDL_RenderReadPixels(shell.renderer,nullptr),SDL_DestroySurface);
        require(surface!=nullptr);
        return surface;
    };
    const auto expect_pixel=[&](SDL_Surface* surface,float x,float y,SDL_Color expected,const char* failure) {
        // SDL readback returns physical viewport pixels, not logical coordinates.
        const int px=static_cast<int>(x*static_cast<float>(surface->w)/static_cast<float>(shell.canvas.width));
        const int py=static_cast<int>(y*static_cast<float>(surface->h)/static_cast<float>(shell.canvas.height));
        Uint8 red{},green{},blue{},alpha{};
        require(SDL_ReadSurfacePixel(surface,px,py,&red,&green,&blue,&alpha));
        check(red==expected.r&&green==expected.g&&blue==expected.b,failure);
    };
    auto surface=capture();
    expect_pixel(surface.get(),layout.players.x+10,layout.players.y+layout.players.h*0.75F,
        retro::center_palette.surface,"Players panel must be white");
    expect_pixel(surface.get(),layout.center.x+8,layout.center.y+30,
        retro::center_palette.surface,"Turn panel must be white");
    expect_pixel(surface.get(),layout.detail.x+layout.detail.w-12,layout.detail.y+layout.detail.h-12,
        retro::center_palette.control,"Property detail must be light grey");
    expect_pixel(surface.get(),layout.players.x+layout.players.w-10,layout.players.y+38,
        retro::center_palette.control,"Player row must be light grey");
    expect_pixel(surface.get(),layout.cells[20].x+10,layout.cells[20].y+10,
        retro::background,"Perimeter must remain dark");
    expect_pixel(surface.get(),static_cast<float>(shell.canvas.width)-12,12,
        retro::panel,"Menu bar must remain dark");
    check(&shell.ui.colors()==&retro::dark_palette,"Light palette leaked beyond board interior");
    const float die=std::min({54.0F,(layout.center.w-8)*0.39F,layout.center.h*0.15F});
    const float dice_left=layout.center.x+4+(layout.center.w-8-2*die-8)/2;
    const float dice_top=layout.center.y+18;
    const auto check_dice=[&](SDL_Color color) {
        auto pixels=capture();
        for(const float left:{dice_left,dice_left+die+8}) {
            expect_pixel(pixels.get(),left+die*0.03F,dice_top+die*0.5F,color,"Dice edge must match current player's color");
            expect_pixel(pixels.get(),left+die*0.12F,dice_top+die*0.5F,SDL_Color{255,255,255,255},"Dice face must remain white");
        }
    };
    check_dice(retro::player_color(0,shell.appearance));
    std::swap(shell.appearance.colors[0],shell.appearance.colors[1]);
    shell.draw(nullptr,false);
    check_dice(retro::player_color(0,shell.appearance));
    // Starting-order changes immediately in the engine, but the animation
    // should stay the color of the actual roller until it ends.
    const auto previous_preferences=shell.controller.preferences();
    auto animated_preferences=previous_preferences;
    animated_preferences.dice_animation=true;animated_preferences.sound=false;
    shell.controller.set_preferences(animated_preferences);
    check(shell.controller.submit(*decision_context(shell.controller.game()),shell.actions.front()),"First order roll");
    shell.tick(0);shell.draw(nullptr,false);
    check_dice(retro::player_color(0,shell.appearance));
    shell.controller.skip_delay();shell.draw(nullptr,false);
    check_dice(retro::player_color(1,shell.appearance));
    shell.controller.set_preferences(previous_preferences);
    shell.restart();shell.tick(0);

    shell.show(Modal::portfolio);
    shell.portfolio_player=static_cast<PlayerId>(1);
    shell.draw(nullptr,false);
    surface=capture();
    expect_pixel(surface.get(),layout.interior.x+9,layout.interior.y+40,
        retro::panel,"Portfolio dialog must remain dark");
    shell.close();

    shell.open_setup();
    shell.draw(nullptr,false);
    surface=capture();
    const float setup_w=std::min(static_cast<float>(shell.canvas.width)-18,std::max(620.0F,layout.interior.w-8));
    const float setup_h=std::min(static_cast<float>(shell.canvas.height)-24,std::max(432.0F,layout.interior.h-8));
    const float setup_x=(static_cast<float>(shell.canvas.width)-setup_w)/2;
    const float setup_y=(static_cast<float>(shell.canvas.height)-setup_h)/2;
    expect_pixel(surface.get(),setup_x+5,setup_y+45,retro::center_palette.surface,"New Game background must be white");
    expect_pixel(surface.get(),setup_x+8,setup_y+12,retro::center_palette.control,"New Game heading must be light grey");
    expect_pixel(surface.get(),layout.cells[20].x+10,layout.cells[20].y+10,retro::background,"New Game perimeter must remain dark");
    check(&shell.ui.colors()==&retro::dark_palette,"Setup palette leaked after rendering");
    const float category_y=setup_y+30+31+18+6*26+5+33;
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=setup_x+25;click.button.y=category_y+10;
    shell.draw(&click,false);
    shell.draw(nullptr,false);
    surface=capture();
    expect_pixel(surface.get(),setup_x+5,setup_y+45,retro::center_palette.surface,"Rules page background must be white");
    expect_pixel(surface.get(),setup_x+setup_w-30,setup_y+100,retro::center_palette.control,"Rules list must be light grey");
    check(shell.setup.cancel_page(shell.ui),"Expected rule category to be open");
    shell.draw(nullptr,false);
    click.button.x=setup_x+130;
    // Preset row is 33 logical pixels above the category buttons.
    click.button.y=category_y-33+10;
    shell.draw(&click,false);shell.draw(nullptr,false);
    surface=capture();
    expect_pixel(surface.get(),setup_x+5,setup_y+45,retro::center_palette.surface,"Preset page background must be white");
    check(shell.setup.cancel_page(shell.ui),"Expected preset chooser to be open");
    shell.close();
    shell.settings.pinned_menu=pinned;
    shell.restart();
}

void fullscreen_escape_smoke(Shell& shell) {
    shell.restart();
    shell.open_setup();
    const auto lineup=shell.setup.draft().lineup;
    SDL_KeyboardEvent key{};key.key=SDLK_F11;
    check(shell.keyboard(key)&&shell.settings.fullscreen,"F11 failed to enter fullscreen");
    require(SDL_SyncWindow(shell.window));
    shell.draw(nullptr,false);
    const auto layout=retro::board_layout(shell.canvas);
    const float w=std::min(static_cast<float>(shell.canvas.width)-18,std::max(620.0F,layout.interior.w-8));
    const float h=std::min(static_cast<float>(shell.canvas.height)-24,std::max(432.0F,layout.interior.h-8));
    const float x=(static_cast<float>(shell.canvas.width)-w)/2;
    const float y=(static_cast<float>(shell.canvas.height)-h)/2;
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=x+25;click.button.y=y+30+31+18+6*26+5+33+10;
    shell.draw(&click,false);shell.draw(nullptr,false);
    key.key=SDLK_ESCAPE;
    check(shell.keyboard(key)&&shell.fullscreen_active(),"Escape left fullscreen instead of closing rule submenu");
    check(shell.modal==Modal::new_game&&shell.setup.draft().lineup==lineup&&shell.running,
        "Escape failed to return from rule submenu to setup");
    key.repeat=true;
    check(shell.keyboard(key)&&shell.modal==Modal::new_game&&shell.fullscreen_active(),"Held Escape cancelled setup");
    key.repeat=false;
    check(shell.keyboard(key)&&shell.modal==Modal::none&&shell.fullscreen_active(),"Escape failed to cancel setup first");
    shell.command(Command::menu);
    check(shell.open_menu.has_value(),"Failed to open menu in fullscreen");
    check(shell.keyboard(key)&&!shell.open_menu&&shell.fullscreen_active(),"Escape failed to dismiss menu first");
    check(shell.keyboard(key)&&!shell.settings.fullscreen,"Escape failed to exit fullscreen");
    require(SDL_SyncWindow(shell.window));
    check(!shell.fullscreen_active(),"Native fullscreen flag remained set");
    shell.resize();
    shell.restart();
}

void board_smoke(Shell& shell) {
    for(const retro::Canvas canvas: {retro::Canvas{640,480},retro::Canvas{800,600},retro::Canvas{1066,600},retro::Canvas{1600,900}}) {
        const auto layout=retro::board_layout(canvas);
        check(layout.cells[0].x>layout.cells[10].x && layout.cells[0].y>layout.cells[20].y &&
            layout.cells[30].x>layout.cells[20].x,"Board orientation");
        for(std::size_t i=0;i<layout.cells.size();++i) {
            const auto a=layout.cells[i];
            check(a.w>0&&a.h>0&&a.x>=0&&a.y>=0&&a.x+a.w<=static_cast<float>(canvas.width)+0.01F&&
                a.y+a.h<=static_cast<float>(canvas.height)+0.01F,"Board cell outside canvas");
            for(std::size_t j=i+1;j<layout.cells.size();++j) {
                const auto b=layout.cells[j];
                const float overlap_x=std::min(a.x+a.w,b.x+b.w)-std::max(a.x,b.x);
                const float overlap_y=std::min(a.y+a.h,b.y+b.h)-std::max(a.y,b.y);
                check(overlap_x<0.01F||overlap_y<0.01F,"Overlapping board cells");
            }
        }
        // Board pieces must stand taller than they are wide, and even six
        // occupants must fit independently in a horizontal, side or jail slot.
        const auto horizontal=layout.cells[1],side=layout.cells[11],jail=layout.cells[10];
        const auto split=retro::jail_layout(jail);
        const auto card=retro::card_layout(layout.interior);
        const auto inside=[](SDL_FRect a,SDL_FRect b) {
            return a.w>0&&a.h>0&&a.x>=b.x&&a.y>=b.y&&a.x+a.w<=b.x+b.w+0.01F&&a.y+a.h<=b.y+b.h+0.01F;
        };
        check(inside(split.jailed,jail)&&inside(split.visiting,jail)&&split.jailed.x+split.jailed.w<split.visiting.x,
            "Jail vertical divider outside corner");
        check(inside(split.jail_label,split.jailed)&&inside(split.art,split.jailed)&&inside(split.jailed_tokens,split.jailed)&&
            inside(split.visiting_label,split.visiting)&&inside(split.visiting_art,split.visiting)&&inside(split.visiting_tokens,split.visiting)&&
            split.jail_label.y+split.jail_label.h<=split.art.y&&split.art.y+split.art.h<=split.jailed_tokens.y&&
            split.visiting_label.y+split.visiting_label.h<=split.visiting_art.y&&
            split.visiting_art.y+split.visiting_art.h<=split.visiting_tokens.y,"Jail label, art and token areas overlap");
        check(inside(card.dialog,layout.interior)&&inside(card.header,card.dialog)&&inside(card.player,card.dialog)&&
            inside(card.art,card.dialog)&&inside(card.body,card.dialog)&&inside(card.acknowledge,card.dialog)&&
            card.art.x+card.art.w<card.body.x&&card.body.y+card.body.h<card.acknowledge.y&&card.body.w>=160,
            "Card artwork, text or acknowledgment no longer fit");
        for(const auto position:{0U,20U,30U}) {
            const auto cell=layout.cells[position];
            const auto corner=retro::corner_layout(cell);
            check(inside(corner.art,cell)&&inside(corner.label,cell)&&inside(corner.tokens,cell)&&
                corner.art.y+corner.art.h<corner.label.y&&corner.label.y+corner.label.h<corner.tokens.y&&
                corner.art.h>=24&&retro::board_token_slots(corner.tokens,6).size()==6,
                "Enlarged corner artwork overlaps label or tokens");
        }
        const auto icon=retro::deed_art_rect(layout,5);
        const float old_horizontal_band=std::clamp(horizontal.h*0.18F,13.0F,19.0F);
        check(icon.w>old_horizontal_band-2&&
            horizontal.h-retro::deed_band_size(horizontal,false)-29-13-7>=12,
            "Larger deed artwork must preserve horizontal property name clearance");
        for(const auto position:{5U,12U,15U,25U,28U,35U}) {
            const bool vertical=(position>10&&position<20)||(position>30&&position<40);
            const auto cell=layout.cells[position];
            const float band=retro::deed_band_size(cell,vertical);
            const SDL_FRect band_rect=vertical?SDL_FRect{cell.x+2,cell.y+2,band,cell.h-4}:
                SDL_FRect{cell.x+2,cell.y+2,cell.w-4,band};
            const auto other=retro::deed_art_rect(layout,position);
            check(inside(other,band_rect)&&other.w==icon.w&&other.h==icon.h,"Deed artwork sizes differ by orientation");
        }
        for(const auto region: {SDL_FRect{horizontal.x+3,horizontal.y+horizontal.h-31,horizontal.w-6,29},
            SDL_FRect{side.x+side.w-33,side.y+2,31,side.h-4},split.jailed_tokens,split.visiting_tokens}) {
            for(std::size_t count=1;count<=6;++count) {
                const auto slots=retro::board_token_slots(region,count);
                check(slots.size()==count,"Token packing lost a player");
                for(std::size_t i=0;i<slots.size();++i) {
                    const auto slot=slots[i];
                    check(slot.w>0&&slot.h>slot.w&&slot.x>=region.x&&slot.y>=region.y&&
                        slot.x+slot.w<=region.x+region.w+0.01F&&slot.y+slot.h<=region.y+region.h+0.01F,
                        "Upright token outside reserved space");
                    if(count==1&&region.h>=29) check(slot.h>24,"Single board token too short");
                    for(std::size_t j=i+1;j<slots.size();++j) {
                        const auto other=slots[j];
                        check(std::min(slot.x+slot.w,other.x+other.w)<=std::max(slot.x,other.x)||
                            std::min(slot.y+slot.h,other.y+other.h)<=std::max(slot.y,other.y),
                            "Board tokens overlap");
                    }
                }
            }
        }
        check(layout.players.w>0&&layout.center.w>0&&layout.detail.w>0,"Missing inner panel");
        check(layout.players.x+layout.players.w<layout.center.x&&layout.center.x+layout.center.w<layout.detail.x,
            "Panel ordering");
    }
    for(const auto& board:{make_us_board(),make_uk_board()}) {
        for(const auto& space:board.spaces())
            check(retro::board_art(space).has_value()==(space.kind!=SpaceKind::street),"Special space artwork missing");
        for(std::size_t count=2;count<=6;++count) {
            std::vector<PlayerSetup> players;
            for(std::size_t i=0;i<count;++i)
                players.push_back({"Player "+std::to_string(i+1),ControllerKind::human,{}});
            GameState preview(board,SetupRules{},players,42);
            const auto before=serialize_game(preview);
            for(int scale:{75,100,125}) {
                const auto canvas=retro::logical_canvas(1024,768,scale);
                require(SDL_SetRenderLogicalPresentation(shell.renderer,canvas.width,canvas.height,SDL_LOGICAL_PRESENTATION_LETTERBOX));
                shell.ui.begin();shell.ui.clear();
                (void)retro::draw_board(shell.ui,retro::board_layout(canvas),preview,std::nullopt);
                shell.ui.end();
            }
            check(serialize_game(preview)==before,"Board art changed game state");
        }
    }
    shell.resize();
    using Id=PlayerId;
    const auto one=static_cast<Id>(1),two=static_cast<Id>(2),three=static_cast<Id>(3),
        four=static_cast<Id>(4),five=static_cast<Id>(5),six=static_cast<Id>(6);
    SetupRules rules;rules.advanced_controls_enabled=true;rules.require_complete_group=false;
    rules.require_even_building=false;rules.income_tax_mode=IncomeTaxMode::choice;
    // Deliberately independent board IDs prove the perimeter uses positions.
    auto spaces=make_us_board().spaces();
    for(std::size_t i=0;i<spaces.size();++i) spaces[i].id=static_cast<SpaceId>(100U+i*3U);
    GameState game(BoardDefinition{"display-test",1,"$",spaces},rules,
        {{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}},{"Carol",ControllerKind::human,{}},
         {"Dan",ControllerKind::human,{}},{"Eve",ControllerKind::human,{}},{"Frank",ControllerKind::human,{}}},42);
    shell.close();shell.controller.replace_game(game);shell.selected_space.reset();shell.tick(0);shell.draw();
    // All six tokens occupy GO. A clicked cell must select its data ID and
    // clicking a player opens a read-only portfolio, without changing state.
    const auto original=serialize_game(shell.controller.game());
    const auto layout=retro::board_layout(shell.canvas);
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=layout.cells[1].x+layout.cells[1].w/2;
    click.button.y=layout.cells[1].y+layout.cells[1].h/2;
    shell.draw(&click);check(shell.selected_space==spaces[1].id,"Board click uses position, not ID");
    check(serialize_game(shell.controller.game())==original,"Property inspection mutated game");
    click.button.x=layout.players.x+layout.players.w/2;click.button.y=layout.players.y+25;
    shell.draw(&click);check(shell.modal==Modal::portfolio&&shell.portfolio_player==one,"Player portfolio click");
    check(serialize_game(shell.controller.game())==original,"Portfolio inspection mutated game");shell.close();

    const auto pos=[&](std::size_t i){return game.board().at_position(i).id;};
    game.roll_for_order(one,DiceRoll{5,6});game.roll_for_order(two,DiceRoll{4,6});
    game.roll_for_order(three,DiceRoll{4,5});game.roll_for_order(four,DiceRoll{3,5});
    game.roll_for_order(five,DiceRoll{3,4});game.roll_for_order(six,DiceRoll{2,4});
    const auto land=[&](Id id,std::size_t destination){
        game.advanced_relocate(id,pos((destination+37)%40));
        (void)game.roll_movement(id,DiceRoll{1,2});
        check(game.pending_landing()&&game.pending_landing()->space==pos(destination),"Fixture landing");
    };
    land(one,1);game.purchase_landing(one,game.preview_purchase(one));
    land(two,5);game.purchase_landing(two,game.preview_purchase(two));
    land(three,6);game.purchase_landing(three,game.preview_purchase(three));
    game.advanced_relocate(four,pos(27));
    check(game.roll_movement(four,DiceRoll{1,2}).outcome==MoveOutcome::sent_to_jail,"Go to Jail fixture");
    land(five,10);game.resolve_no_action_landing(five);
    land(six,4);
    check(game.player(four).jailed&&!game.player(five).jailed&&game.player(four).location==game.player(five).location,
        "Jail and visiting fixture");
    const auto hidden=retro::portfolio_details(game,six);
    check(std::find(hidden.begin(),hidden.end(),"Net worth: hidden")!=hidden.end()&&
        !visible_net_worth(game,six)&&visible_net_worth(game,one),"Tax privacy");
    shell.controller.replace_game(game);shell.tick(0);shell.draw();
    shell.portfolio_player=six;shell.show(Modal::portfolio);shell.draw();shell.close();
    (void)game.resolve_tax_landing(six,TaxChoice::flat);
    check(visible_net_worth(game,six).has_value(),"Net worth restored after tax choice");
    for(unsigned i=0;i<rules.houses_before_hotel+1;++i) game.build(one,pos(1),game.preview_build(one,pos(1)));
    land(one,20);game.resolve_no_action_landing(one);
    game.mortgage(two,pos(5));land(two,10);game.resolve_no_action_landing(two);
    for(unsigned i=0;i<2;++i) game.build(three,pos(6),game.preview_build(three,pos(6)));
    check(retro::holdings(game,one).hotels==1&&retro::holdings(game,two).mortgaged==1&&
        retro::holdings(game,three).houses==2,"Development and mortgage summaries");
    const auto deed=retro::deed_details(game,pos(5));
    check(std::find(deed.begin(),deed.end(),"MORTGAGED - no rent")!=deed.end(),"Mortgage detail");
    for(const auto id:{one,two,three,four,five,six}) game.advanced_relocate(id,pos(1));
    shell.controller.replace_game(game);shell.selected_space=pos(1);shell.detail_offset=0;shell.tick(0);shell.draw();
    const auto state=serialize_game(shell.controller.game());
    for(const auto dimensions:{retro::Canvas{640,480},retro::Canvas{800,600},retro::Canvas{1066,600}}) {
        shell.canvas=dimensions;
        require(SDL_SetRenderLogicalPresentation(shell.renderer,dimensions.width,dimensions.height,SDL_LOGICAL_PRESENTATION_LETTERBOX));
        shell.draw();
    }
    check(serialize_game(shell.controller.game())==state,"Rendering altered engine state");
    shell.resize();shell.restart();
}

void movement_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    SetupRules rules;rules.advanced_controls_enabled=true;
    GameState game(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    game.advanced_relocate(a,game.board().at_position(37).id);
    game.advanced_set_next_throw(a,DiceRoll{3,4});
    shell.restart();shell.controller.replace_game(game);
    shell.settings.gameplay={Speed::normal,true,true};shell.controller.set_preferences(shell.settings.gameplay);
    shell.tick(0);shell.dispatch(true);shell.tick(0);
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(37).id,"Movement start");
    check(shell.pending_go&&shell.controller.pending_go_credit()&&shell.pending_go->credit.amount==200&&!shell.go_bill,"GO payment waits for token");
    const std::string landing="Alice: Roll dice (3 + 4) -> "+game.board().at_position(4).name;
    const auto landed=[&] {return std::count(shell.game_log.begin(),shell.game_log.end(),landing);};
    check(landed()==0&&shell.arrival_log.has_value(),"Destination logged before token moved");
    shell.draw();
    shell.tick(199);
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(37).id,"Movement dwell");
    shell.tick(1);
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(38).id,"Movement step");
    const auto before=serialize_game(shell.controller.game());
    shell.toggle_pause();check(shell.controller.pause_pending(),"Pause during travel must queue");
    shell.tick(399);
    check(shell.pending_go&&shell.controller.pending_go_credit(),"GO payment before crossing");
    shell.tick(1);
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(0).id&&
        !shell.pending_go&&!shell.controller.pending_go_credit(),"GO payment at crossing");
    check(std::count(shell.game_log.begin(),shell.game_log.end(),"Alice: GO +$200")==1,"GO log missing or duplicated");
    check(landed()==0,"Destination logged while crossing GO");
    check(shell.go_bill&&shell.go_bill->credit.player==a&&shell.go_bill->credit.amount==200&&shell.go_bill->elapsed==0,
        "GO bill did not appear at arrival");
    shell.tick(600);shell.draw();
    shell.toggle_pause();check(!shell.controller.pause_pending(),"Cancel queued pause");
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->location==game.board().at_position(3).id,"Movement crosses GO");
    shell.tick(200);shell.draw();
    check(!shell.controller.displayed_token()&&shell.controller.game().player(a).location==game.board().at_position(4).id,"Movement destination");
    check(landed()==1&&!shell.arrival_log,"Arrival log missing or duplicated");
    check(std::count(shell.game_log.begin(),shell.game_log.end(),"Alice: GO +$200")==1,"GO payment repeated");
    check(shell.go_bill&&shell.go_bill->elapsed==800,"GO bill vanished while token was moving");
    check(serialize_game(shell.controller.game())==before,"Presentation altered engine state");
    shell.tick(400);check(!shell.go_bill,"GO bill did not expire");
    shell.restart();shell.controller.replace_game(game);
    shell.toggle_fast_mode();
    shell.tick(0);shell.dispatch(true);shell.tick(0);
    check(!shell.go_bill&&!shell.pending_go&&std::count(shell.game_log.begin(),shell.game_log.end(),"Alice: GO +$200")==1,
        "Fast Mode must credit GO instantly without a bill animation");
    check(landed()==1&&!shell.arrival_log,"Fast Mode did not publish arrival immediately");
    shell.toggle_fast_mode();
    shell.restart();shell.controller.replace_game(game);
    shell.controller.set_preferences({Speed::normal,true,false,0,true});
    shell.tick(0);shell.dispatch(true);shell.tick(0);
    check(landed()==0&&shell.controller.animated_dice(),"Destination revealed during dice roll");
    shell.toggle_fast_mode();shell.tick(0);
    check(landed()==1&&!shell.arrival_log,"Skipping movement lost or duplicated destination log");
    shell.toggle_fast_mode();
    shell.restart();
}

void jail_sound_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    SetupRules rules;rules.advanced_controls_enabled=true;
    GameState game(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    game.advanced_relocate(a,game.board().at_position(27).id);
    game.advanced_set_next_throw(a,DiceRoll{1,2});
    shell.restart();shell.controller.replace_game(game);
    shell.controller.set_preferences({Speed::normal,true,false,1000,true});
    shell.tick(0);shell.dispatch(true);shell.tick(0);
    check(shell.pending_jail_sound==a,"Jail cue must wait for landing");
    shell.tick(650+400);
    check(shell.pending_jail_sound==a,"Jail cue fired before Go to Jail");
    shell.tick(200);
    check(shell.controller.displayed_token()&&shell.controller.displayed_token()->jail_landing&&
        !shell.pending_jail_sound,"Go to Jail landing did not consume cue");
    shell.tick(200);
    check(!shell.pending_jail_sound&&shell.controller.game().player(a).jailed,"Jail transfer repeated cue");
    shell.restart();shell.controller.replace_game(game);
    shell.controller.set_preferences({Speed::very_fast,false,false,0,true});
    shell.tick(0);shell.dispatch(true);shell.tick(0);
    check(shell.pending_jail_sound==a,"Instant movement cue must wait for dice");
    shell.tick(650);
    check(!shell.pending_jail_sound,"Instant movement missed jail cue");

    // Reproduce fullscreen transition during the actual jailed player's
    // decision without replacing the engine or losing available options.
    auto jailed=game;(void)jailed.roll_movement(a);
    while(jailed.phase()==TurnPhase::awaiting_turn_end||jailed.phase()==TurnPhase::between_turns)
        jailed.continue_turn(*jailed.current_player());
    jailed.advanced_relocate(b,jailed.board().at_position(17).id);
    (void)jailed.roll_movement(b,DiceRoll{1,2});(void)jailed.resolve_no_action_landing(b);
    while(jailed.phase()==TurnPhase::awaiting_turn_end||jailed.phase()==TurnPhase::between_turns)
        jailed.continue_turn(*jailed.current_player());
    shell.restart();shell.controller.replace_game(jailed);
    shell.controller.set_preferences({Speed::very_fast,false,false,0});
    shell.tick(0);shell.draw();
    const auto state=serialize_game(shell.controller.game());
    check(shell.controller.game().player(a).jailed&&shell.controller.game().current_player()==a,
        "Jail decision fixture missing");
    shell.set_fullscreen(true);shell.resize_if_needed();shell.draw();
    shell.set_fullscreen(false);shell.resize_if_needed();shell.draw();
    check(serialize_game(shell.controller.game())==state,"Fullscreen changed jail decision");
    shell.restart();
}

void financial_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    SetupRules rules;rules.advanced_controls_enabled=true;rules.auctions_enabled=false;
    GameState game(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    game.enable_transaction_windows();game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    const auto rail=game.board().at_position(5).id,target=game.board().at_position(8).id;
    (void)game.roll_movement(a,DiceRoll{2,3});game.purchase_landing(a,game.preview_purchase(a));
    const auto finish=[&] {
        while(game.phase()==TurnPhase::awaiting_turn_end||game.phase()==TurnPhase::between_turns) game.continue_turn(*game.current_player());
    };
    finish();(void)game.roll_movement(b,DiceRoll{1,2});game.purchase_landing(b,game.preview_purchase(b));finish();
    game.advanced_set_cash(a,50);(void)game.roll_movement(a,DiceRoll{1,2});
    shell.close();shell.controller.replace_game(game);shell.tick(0);
    const auto unfunded=serialize_game(shell.controller.game());
    SDL_KeyboardEvent warning_key{};warning_key.key=SDLK_Y;
    check(shell.keyboard(warning_key)&&shell.modal==Modal::purchase_warning,"Unaffordable Y did not warn");
    check(shell.purchase_warning.size()==7&&shell.purchase_warning[2]=="Purchase price: $100"&&
        shell.purchase_warning[3]=="Available cash: $50"&&shell.purchase_warning[4]=="Additional cash needed: $50",
        "Purchase warning amounts incorrect");
    shell.tick(1000);shell.draw();
    check(serialize_game(shell.controller.game())==unfunded,"Purchase warning changed game");
    warning_key.key=SDLK_SPACE;
    check(shell.keyboard(warning_key)&&shell.modal==Modal::none,"Space did not dismiss warning");
    check(serialize_game(shell.controller.game())==unfunded,"Warning dismissal changed game");
    const auto center=retro::board_layout(shell.canvas).center;
    const float width=center.w-8;
    const float die=std::min({54.0F,width*0.39F,center.h*0.15F});
    SDL_Event warning_click{};warning_click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;warning_click.button.button=SDL_BUTTON_LEFT;
    warning_click.button.x=center.x+4+width*0.25F;
    warning_click.button.y=center.y+4+die+48+3+std::clamp(center.h*0.20F,40.0F,112.0F)+10;
    shell.draw(&warning_click);
    check(shell.modal==Modal::purchase_warning,"Unaffordable Yes button did not warn");
    const auto warning_rect=shell.purchase_warning_rect();
    warning_click.button.x=warning_rect.x+warning_rect.w/2;
    warning_click.button.y=warning_rect.y+warning_rect.h-20;
    shell.draw(&warning_click);
    check(shell.modal==Modal::none&&serialize_game(shell.controller.game())==unfunded,
        "Warning OK button did not preserve purchase");
    SDL_KeyboardEvent mortgage_key{};mortgage_key.key=SDLK_M;
    check(shell.keyboard(mortgage_key),"M did not open mortgage window");shell.draw();
    check(shell.modal==Modal::transaction&&shell.financial_mode==D::debt_mortgage,"Purchase financing not opened");
    check(shell.financial_deeds==std::vector<SpaceId>{rail},"Financing shortcut assignment");
    SDL_KeyboardEvent key{};key.key=SDLK_A;
    check(shell.keyboard(key),"Mortgage shortcut not handled");shell.tick(0);shell.draw();
    check(shell.controller.game().property(rail).mortgage_principal.has_value(),"Mortgage shortcut did not execute");
    check(shell.controller.game().can_purchase_landing(a),"Mortgage did not fund purchase");
    const auto funded=serialize_game(shell.controller.game());
    key.repeat=true;check(shell.keyboard(key),"Repeated mortgage shortcut not consumed");shell.tick(0);
    key.repeat=false;check(shell.keyboard(key),"Disabled mortgage shortcut not handled");shell.tick(0);
    check(!shell.financial_status.empty()&&shell.financial_deeds==std::vector<SpaceId>{rail},"Stable disabled shortcut");
    check(serialize_game(shell.controller.game())==funded,"Repeated shortcut changed state");
    shell.close();shell.tick(0);shell.draw();
    check(shell.controller.game().pending_landing()->space==target&&shell.binary_choice().has_value(),"Financing lost pending decision");
    check(serialize_game(shell.controller.game())==funded,"Closing finance dialog mutated game");
    key.key=SDLK_Y;check(shell.keyboard(key),"Funded purchase shortcut");shell.tick(0);
    check(shell.controller.game().property(target).owner==a,"Funded purchase not executed");
    // A separate construction window: no operation before selecting a mode,
    // and A/B remain assigned as even construction eligibility changes.
    rules.require_even_building=true;
    GameState construction(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    construction.enable_transaction_windows();
    construction.roll_for_order(a,DiceRoll{5,6});construction.roll_for_order(b,DiceRoll{1,2});
    const auto first=construction.board().at_position(1).id,second=construction.board().at_position(3).id;
    construction.advanced_relocate(a,construction.board().at_position(38).id);
    (void)construction.roll_movement(a,DiceRoll{1,2});construction.purchase_landing(a,construction.preview_purchase(a));
    const auto end=[&] {
        while(construction.phase()==TurnPhase::awaiting_turn_end||construction.phase()==TurnPhase::between_turns)
            construction.continue_turn(*construction.current_player());
    };
    end();construction.advanced_relocate(b,construction.board().at_position(17).id);
    (void)construction.roll_movement(b,DiceRoll{1,2});construction.resolve_no_action_landing(b);end();
    construction.advanced_relocate(a,construction.board().at_position(0).id);
    (void)construction.roll_movement(a,DiceRoll{1,2});construction.purchase_landing(a,construction.preview_purchase(a));end();
    construction.advanced_relocate(b,construction.board().at_position(17).id);
    (void)construction.roll_movement(b,DiceRoll{1,2});construction.resolve_no_action_landing(b);end();
    shell.close();shell.controller.replace_game(construction);shell.tick(0);
    SDL_KeyboardEvent build_key{};build_key.key=SDLK_B;
    check(shell.keyboard(build_key),"B did not open construction window");shell.draw();
    check(!shell.financial_mode&&shell.financial_deeds==std::vector<SpaceId>{first,second},"Separate construction operation required");
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=(static_cast<float>(shell.canvas.width)-552)/2+40;
    click.button.y=(static_cast<float>(shell.canvas.height)-390)/2+116;
    shell.draw(&click);check(shell.financial_mode==D::build,"Buy mode button");
    key.key=SDLK_A;check(shell.keyboard(key),"Build shortcut");shell.tick(0);
    check(shell.controller.game().property(first).development_costs.size()==1,"First house not built");
    check(shell.keyboard(key),"Disabled build shortcut");shell.tick(0);
    check(shell.controller.game().property(first).development_costs.size()==1,"Uneven build accepted");
    key.key=SDLK_B;check(shell.keyboard(key),"Second house shortcut");shell.tick(0);
    check(shell.controller.game().property(second).development_costs.size()==1,"Second house not built");
    click.button.x+=259;shell.draw(&click);check(shell.financial_mode==D::debt_sell,"Sell mode button");
    key.key=SDLK_A;check(shell.keyboard(key),"Sell shortcut");shell.tick(0);
    check(shell.controller.game().property(first).development_costs.empty()&&
        shell.controller.game().property(second).development_costs.size()==1,"Sale affected wrong property");
    shell.restart();
}

void trade_smoke(Shell& shell) {
    for(const auto canvas:{retro::Canvas{640,480},retro::Canvas{800,600},retro::Canvas{1066,600},retro::Canvas{1600,900}}) {
        const auto interior=retro::board_layout(canvas).interior;
        const TradeLayout layout(canvas);
        const auto r=layout.rect;
        check(r.x>=interior.x&&r.y>=interior.y&&r.x+r.w<=interior.x+interior.w&&
            r.y+r.h<=interior.y+interior.h,"Trade dialog covers perimeter");
        check(layout.footer-(layout.y+24+53)-63>=48,"Trade asset list is too short");
        check((layout.footer-layout.y-24-64)*0.55F>=46,"Trade review cannot fit both sections");
    }

    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    SetupRules rules;rules.advanced_controls_enabled=true;rules.auctions_enabled=false;
    rules.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test release",CardAction::release_card,0,0,{}}}};
    rules.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,{{2,"Test release",CardAction::release_card,0,0,{}}}};
    GameState game(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    game.enable_transaction_windows();game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    const auto at=[&](std::size_t n){return game.board().at_position(n).id;};
    const auto land=[&](PlayerId id,std::size_t n) {
        game.advanced_relocate(id,at((n+37)%40));(void)game.roll_movement(id,DiceRoll{1,2});
    };
    const auto end=[&] {
        while(game.phase()==TurnPhase::awaiting_turn_end||game.phase()==TurnPhase::between_turns) game.continue_turn(*game.current_player());
    };
    const auto buy=[&](PlayerId id,std::size_t n){land(id,n);game.purchase_landing(id,game.preview_purchase(id));end();};
    buy(a,3);buy(b,5);buy(a,6);buy(b,8);
    land(a,7);(void)game.draw_card(a);end();land(b,17);(void)game.draw_card(b);end();
    game.mortgage(a,at(3));
    shell.close();shell.shown_trade.reset();shell.controller.replace_game(game);
    shell.settings.gameplay={Speed::very_fast,false,false};shell.controller.set_preferences(shell.settings.gameplay);
    shell.tick(0);SDL_KeyboardEvent trade_key{};trade_key.key=SDLK_T;
    check(shell.keyboard(trade_key),"T did not open trade window");shell.draw();
    check(shell.modal==Modal::transaction,"Trade editor not opened");
    const auto state=serialize_game(shell.controller.game());
    const TradeLayout layout(shell.canvas);
    const float x=layout.x,y=layout.y,right=layout.right,footer=layout.footer;
    shell.appearance.colors={4,5,2,3,0,1};
    const auto check_trade_colors=[&](float top) {
        shell.draw(nullptr,false);
        std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> pixels(
            SDL_RenderReadPixels(shell.renderer,nullptr),SDL_DestroySurface);
        require(pixels!=nullptr);
        for(std::size_t seat=0;seat<2;++seat) {
            const float xx=seat==0?x:right;
            const int px=static_cast<int>((xx+8)*static_cast<float>(pixels->w)/static_cast<float>(shell.canvas.width));
            const int py=static_cast<int>((top+8)*static_cast<float>(pixels->h)/static_cast<float>(shell.canvas.height));
            Uint8 red{},green{},blue{},alpha{};
            require(SDL_ReadSurfacePixel(pixels.get(),px,py,&red,&green,&blue,&alpha));
            const auto expected=retro::player_color(seat,shell.appearance);
            check(red==expected.r&&green==expected.g&&blue==expected.b,"Trade heading does not match player color");
        }
    };
    check_trade_colors(y+24);
    const auto click=[&](float px,float py,Uint8 clicks=1) {
        SDL_Event event{};event.type=SDL_EVENT_MOUSE_BUTTON_DOWN;event.button.button=SDL_BUTTON_LEFT;
        event.button.x=px;event.button.y=py;event.button.clicks=clicks;shell.draw(&event);
    };
    for(int i=0;i<3;++i) {
        click(x+12,y+24+53+12+static_cast<float>(i)*22,2);
        click(right+12,y+24+53+12+static_cast<float>(i)*22,2);
    }
    check(shell.trade_draft.offered.deeds.size()==2&&shell.trade_draft.requested.deeds.size()==2,"Multi-deed editor lost an asset");
    check(shell.trade_draft.offered.jail_cards.size()==1&&shell.trade_draft.requested.jail_cards.size()==1,"Jail card editor lost an asset");
    check(shell.trade_draft.mortgage_choices.size()==1,"Mortgage choice not added");
    shell.trade_offer_cash="25";shell.trade_request_cash="50";click(x+15,footer+12);
    check(shell.trade_preview.has_value()&&shell.trade_preview->mortgages.size()==1,"Trade review missing mortgage costs");
    check_trade_colors(y+24);
    check(serialize_game(shell.controller.game())==state,"Review changed game state");
    const auto original=shell.trade_preview->terms;
    click(x+15,footer+12);shell.tick(0);shell.tick(0);shell.draw();
    check(shell.modal==Modal::trade_response&&shell.controller.game().pending_trade().has_value(),"Incoming offer not shown");
    check_trade_colors(y);
    check(shell.controller.game().property(at(3)).owner==a,"Proposed trade transferred ownership");
    SDL_KeyboardEvent key{};key.key=SDLK_C;check(shell.keyboard(key)&&shell.counter_draft,"Counter shortcut");
    check(shell.trade_draft.offered==original.requested&&shell.trade_draft.requested==original.offered,"Counter did not preserve terms");
    const auto pending=serialize_game(shell.controller.game());
    shell.show_trade_response();check(serialize_game(shell.controller.game())==pending&&!shell.counter_draft,"Cancel counter mutated original offer");
    check(shell.keyboard(key)&&shell.counter_draft,"Reopen counter");
    shell.trade_offer_cash="60";shell.draw();click(x+15,footer+12);
    check(shell.trade_preview.has_value(),"Counter review failed");
    click(x+15,footer+12);shell.tick(0);shell.tick(0);shell.draw();
    check(shell.modal==Modal::trade_response&&shell.controller.game().pending_trade()->round==2,"Counter not delivered");
    key.key=SDLK_Y;check(shell.keyboard(key),"Accept shortcut");shell.tick(0);
    check(!shell.controller.game().pending_trade()&&shell.controller.game().property(at(3)).owner==b&&
        shell.controller.game().property(at(5)).owner==a,"Acceptance did not settle trade");
    check(shell.controller.game().player(a).jail_cards==original.requested.jail_cards,"Jail card transfer missing");
    shell.restart();
}

void ai_trade_receipt_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2),c=static_cast<PlayerId>(3);
    SetupRules rules;rules.auctions_enabled=false;
    GameState game(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}},
        {"Observer",ControllerKind::human,{}}},42);
    game.enable_transaction_windows();
    game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{3,4});game.roll_for_order(c,DiceRoll{1,2});
    game.roll_movement(a,DiceRoll{1,2});game.purchase_landing(a,game.preview_purchase(a));
    while(game.phase()==TurnPhase::awaiting_turn_end||game.phase()==TurnPhase::between_turns)
        game.continue_turn(*game.current_player());
    game.substitute_controller(a,ControllerKind::random_ai,AiDifficulty::normal);
    game.substitute_controller(b,ControllerKind::random_ai,AiDifficulty::normal);
    const auto deed=game.board().at_position(3).id;
    const TradeTerms terms{a,b,{100,{deed},{}},{1,{},{}},{}};
    const auto quote=game.preview_trade(terms);
    game.propose_trade(terms,quote);
    shell.controller.set_preferences({Speed::very_fast,false,false,0});
    shell.controller.set_fast_mode(false);
    shell.controller.replace_game(game);shell.clear_presentation("AI trade receipt");
    shell.tick(0);
    check(shell.modal==Modal::trade_receipt&&shell.trade_receipt&&shell.trade_receipt->preview==quote,
        "Completed AI trade receipt missing or incorrect");
    check(!shell.controller.game().pending_trade()&&shell.controller.game().property(deed).owner==b,
        "Receipt shown before trade settlement");
    check(std::any_of(shell.game_log.begin(),shell.game_log.end(),[](const auto& line){
        return line.find("Trade completed: Alice gives")!=std::string::npos;
    }),"AI trade details missing from log");
    const auto settled=serialize_game(shell.controller.game());
    shell.draw();shell.tick(100000);
    check(serialize_game(shell.controller.game())==settled,"Game advanced during AI trade receipt");
    SDL_KeyboardEvent key{};key.key=SDLK_SPACE;
    check(shell.keyboard(key)&&shell.modal==Modal::none&&!shell.trade_receipt&&
        serialize_game(shell.controller.game())==settled,"Receipt acknowledgment advanced engine");
    shell.controller.replace_game(game);shell.clear_presentation("Fast AI trade receipt");
    shell.controller.set_fast_mode(true);shell.tick(0);
    check(shell.modal==Modal::none&&!shell.trade_receipt&&shell.controller.game().property(deed).owner==b&&
        std::any_of(shell.game_log.begin(),shell.game_log.end(),[](const auto& line){
            return line.find("Trade completed: Alice gives")!=std::string::npos;
        }),"Fast Mode interrupted or hid AI trade log");
    shell.controller.set_fast_mode(false);
    shell.restart();
}

void auction_debt_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    SetupRules rules;rules.advanced_controls_enabled=true;rules.income_tax_mode=IncomeTaxMode::flat;
    GameState game(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    game.enable_transaction_windows();game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    const auto at=[&](std::size_t n){return game.board().at_position(n).id;};
    auto auction=game;auction.roll_movement(a,DiceRoll{1,2});auction.decline_landing(a);
    shell.close();shell.settings.gameplay={Speed::very_fast,false,false,0};
    shell.controller.set_preferences(shell.settings.gameplay);shell.controller.replace_game(auction);
    shell.tick(0);shell.draw();
    const TradeLayout l(shell.canvas);
    const auto click=[&](float x,float y) {
        SDL_Event event{};event.type=SDL_EVENT_MOUSE_BUTTON_DOWN;event.button.button=SDL_BUTTON_LEFT;
        event.button.x=x;event.button.y=y;event.button.clicks=1;shell.draw(&event);
    };
    shell.bid_text="2000";click(l.right+12,l.y+130);
    check(!shell.controller.game().auction()->leader,"Unaffordable bid accepted");
    shell.bid_text="25";click(l.right+12,l.y+130);shell.tick(0);
    check(shell.controller.game().auction()->high_bid==25,"Custom bid not accepted");
    SDL_KeyboardEvent key{};key.key=SDLK_B;check(shell.keyboard(key),"Minimum bid shortcut");shell.tick(0);
    check(shell.controller.game().auction()->high_bid==26,"Minimum increment incorrect");
    key.key=SDLK_P;check(shell.keyboard(key),"Withdraw shortcut");shell.tick(0);
    check(shell.controller.game().property(at(3)).owner==b,"Auction did not award deed");

    game.advanced_set_cash(a,0);game.advanced_relocate(a,at(1));game.roll_movement(a,DiceRoll{1,2});(void)game.resolve_tax_landing(a);
    shell.controller.replace_game(game);shell.tick(0);shell.draw();
    const auto debt=serialize_game(shell.controller.game());
    click(l.right+12,l.y+158);
    check(shell.bankruptcy_confirmation.has_value(),"Bankruptcy confirmation not shown");
    key.key=SDLK_N;check(shell.keyboard(key),"Cancel bankruptcy shortcut");
    check(serialize_game(shell.controller.game())==debt&&!shell.bankruptcy_confirmation,"Cancel mutated debt");
    click(l.right+12,l.y+158);key.key=SDLK_Y;check(shell.keyboard(key),"Confirm bankruptcy shortcut");
    check(!shell.controller.game().player(a).active,"Bankruptcy not settled");
    shell.restart();
}

void flow_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    const auto make=[&](bool auction) {
        SetupRules rules;rules.auctions_enabled=auction;rules.advanced_controls_enabled=true;
        GameState game(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
        game.enable_transaction_windows();game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
        game.advanced_set_next_throw(a,DiceRoll{1,2});
        return game;
    };
    const auto key=[&](SDL_Keycode code,bool repeat=false) {
        SDL_KeyboardEvent event{};event.key=code;event.repeat=repeat;
        check(shell.keyboard(event),"Gameplay shortcut unhandled");
    };
    shell.close();shell.settings.gameplay={Speed::very_fast,false,false};shell.controller.set_preferences(shell.settings.gameplay);
    for(bool auction:{false,true}) {
        shell.controller.replace_game(make(auction));shell.tick(0);shell.draw();
        key(SDLK_SPACE);shell.tick(0);shell.draw();shell.tick(0);
        check(shell.binary_choice().has_value(),"No contextual purchase choice");
        const auto before=serialize_game(shell.controller.game());
        key(SDLK_SPACE,true);key(SDLK_SPACE);shell.tick(0);
        check(serialize_game(shell.controller.game())==before,"Space answered purchase question");
        key(SDLK_N,true);shell.tick(0);
        check(serialize_game(shell.controller.game())==before,"Repeated N answered purchase");
        if(auction) key(SDLK_N);
        else {
            shell.draw();
            const auto r=retro::board_layout(shell.canvas).center;
            const float x=r.x+4,y=r.y+4,width=r.w-8;
            const float die=std::min({54.0F,width*0.39F,r.h*0.15F});
            const float action_y=y+die+48;
            const float buttons_y=action_y+3+std::clamp(r.h*0.20F,40.0F,112.0F);
            SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
            click.button.x=x+width*0.75F;click.button.y=buttons_y+10;
            shell.draw(&click);
        }
        check(shell.controller.game().phase()==(auction?TurnPhase::awaiting_auction:TurnPhase::awaiting_turn_end),"No did not use configured action");
    }
    shell.controller.replace_game(make(false));shell.tick(0);key(SDLK_SPACE);shell.tick(0);shell.tick(0);
    key(SDLK_Y);check(shell.controller.game().property(shell.controller.game().board().at_position(3).id).owner==a,"Y did not purchase");
    shell.tick(0);shell.tick(0);
    check(shell.controller.game().phase()==TurnPhase::awaiting_turn_end,"Missing end-turn window");
    key(SDLK_SPACE);shell.tick(0);shell.tick(0);
    check(shell.controller.game().phase()==TurnPhase::awaiting_roll&&shell.controller.game().current_player()==b,"Unnecessary extra continue action");
    // Ordinary list selection is single-click; double-click is a deliberate confirmation.
    SetupRules tax_rules;tax_rules.advanced_controls_enabled=true;tax_rules.income_tax_mode=IncomeTaxMode::choice;
    GameState tax(make_us_board(),tax_rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    tax.enable_transaction_windows();tax.roll_for_order(a,DiceRoll{5,6});tax.roll_for_order(b,DiceRoll{1,2});
    tax.advanced_relocate(a,tax.board().at_position(1).id);(void)tax.roll_movement(a,DiceRoll{1,2});
    shell.controller.replace_game(tax);shell.tick(0);shell.draw();
    const auto r=retro::board_layout(shell.canvas).center;
    const float die=std::min({54.0F,(r.w-8)*0.39F,r.h*0.15F});
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=r.x+15;click.button.y=r.y+4+die+48+10;click.button.clicks=1;
    shell.draw(&click);check(shell.controller.game().phase()==TurnPhase::awaiting_landing,"Single click confirmed list choice");
    click.button.clicks=2;shell.draw(&click);
    check(shell.controller.game().phase()==TurnPhase::awaiting_turn_end,"Double click did not confirm choice");
    shell.restart();
}

void cheating_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    const auto fixture=[&](bool human_owner,std::uint32_t observant=0,std::uint64_t seed=42,bool poor=false) {
        SetupRules rules;rules.cheating_enabled=true;rules.advanced_controls_enabled=true;
        auto profile=make_predefined_ai_profile("normal");
        profile.settings.cheat_probability=100;profile.settings.observant=observant;
        const PlayerSetup human{"Human",ControllerKind::human,{}};
        const PlayerSetup ai{"AI",ControllerKind::predefined_ai,"custom",profile};
        GameState g(make_us_board(),rules,human_owner?std::vector<PlayerSetup>{human,ai}:std::vector<PlayerSetup>{ai,human},seed);
        g.roll_for_order(a,DiceRoll{5,6});g.roll_for_order(b,DiceRoll{1,2});
        g.roll_movement(a,DiceRoll{1,2});g.purchase_landing(a,g.preview_purchase(a));
        if(poor) g.advanced_set_cash(b,0);
        g.roll_movement(b,DiceRoll{1,2});return g;
    };
    shell.controller.set_preferences({Speed::very_fast,false,false,0});
    shell.controller.replace_game(fixture(false));shell.clear_presentation("Rent decision test");shell.tick(0);shell.draw();
    check(shell.controller.game().pending_rent_decision().has_value(),"Human rent prompt not started");
    SDL_KeyboardEvent key{};key.key=SDLK_C;
    check(shell.keyboard(key),"Human evasion key was not consumed");
    shell.tick(0);
    check(shell.controller.game().player(b).advanced.cheats_left==4,"Human evasion did not spend attempt");
    check(shell.rent_evasion_result&&!shell.rent_evasion_result->caught&&shell.rent_evasion_result->amount==4,
        "Successful evasion result missing");
    const auto evaded=serialize_game(shell.controller.game());
    shell.tick(20000);shell.draw(nullptr,false);
    check(shell.rent_evasion_result&&serialize_game(shell.controller.game())==evaded,"Result must wait indefinitely");
    key.key=SDLK_SPACE;
    check(shell.keyboard(key)&&!shell.rent_evasion_result,"Space failed to acknowledge evasion");
    check(serialize_game(shell.controller.game())==evaded,"Acknowledgment also advanced the game");

    // Find a deterministic caught fixture without making detection certain in
    // the actual game. A poor payer must see the result before debt controls.
    std::uint64_t caught_seed=0;
    for(;caught_seed<100;++caught_seed) {
        auto probe=fixture(false,99,caught_seed,true);
        (void)probe.resolve_owned_landing(b,std::nullopt,true);
        if(probe.pending_debt()) break;
    }
    check(caught_seed<100,"Caught evasion fixture not found");
    shell.controller.replace_game(fixture(false,99,caught_seed));shell.clear_presentation("Caught and paid");
    shell.tick(0);key.key=SDLK_C;check(shell.keyboard(key),"Paid evasion key");
    shell.tick(0);shell.draw(nullptr,false);
    check(shell.rent_evasion_result&&shell.rent_evasion_result->caught&&!shell.rent_evasion_result->unpaid&&
          shell.rent_evasion_result->amount==4&&!shell.controller.game().pending_debt(),"Caught paid result missing");
    key.key=SDLK_SPACE;check(shell.keyboard(key)&&!shell.rent_evasion_result,"Caught paid acknowledgment");
    shell.controller.replace_game(fixture(false,99,caught_seed,true));shell.clear_presentation("Caught evasion");
    shell.tick(0);key.key=SDLK_C;check(shell.keyboard(key),"Caught evasion key");
    shell.tick(0);shell.draw(nullptr,false);
    check(shell.rent_evasion_result&&shell.rent_evasion_result->caught&&shell.rent_evasion_result->unpaid&&
          shell.rent_evasion_result->amount==4&&shell.controller.game().pending_debt()&&shell.actions.empty(),
          "Caught result must precede debt actions");
    const auto owing=serialize_game(shell.controller.game());
    shell.tick(20000);key.key=SDLK_N;(void)shell.keyboard(key);
    check(shell.rent_evasion_result&&serialize_game(shell.controller.game())==owing,"Debt advanced before acknowledgment");
    const auto area=retro::board_layout(shell.canvas).interior;
    const float h=std::min(190.0F,area.h-16);
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=area.x+area.w/2;click.button.y=area.y+(area.h-h)/2+h-22;
    shell.draw(&click,false);
    check(!shell.rent_evasion_result&&serialize_game(shell.controller.game())==owing,"OK did not acknowledge caught result cleanly");
    shell.tick(0);shell.draw(nullptr,false);
    check(shell.debt_screen()&&!shell.actions.empty(),"Debt screen not restored after acknowledgment");

    shell.controller.replace_game(fixture(true));shell.clear_presentation("Silent test");shell.tick(0);shell.draw();
    check(shell.controller.game().pending_rent_challenge().has_value()&&shell.actions.empty()&&!shell.bill&&!shell.rent_evasion_result,
        "AI attempted rent evasion visibly or produced a bill");
    key.key=SDLK_SPACE;
    check(shell.keyboard(key),"Silent challenge key not consumed");
    shell.tick(0);
    check(!shell.controller.game().pending_rent_challenge()&&shell.controller.game().last_debt_settlement()->paid>0,
        "Space failed immediate silent challenge");
    shell.restart();
}

void jail_tax_shortcut_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    SetupRules rules;rules.advanced_controls_enabled=true;rules.income_tax_mode=IncomeTaxMode::choice;
    rules.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test release",CardAction::release_card,0,0,{}}}};
    GameState game(make_us_board(),rules,{{"Alice",ControllerKind::human,{}},{"Bob",ControllerKind::human,{}}},42);
    game.enable_transaction_windows();game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    const auto at=[&](std::size_t n){return game.board().at_position(n).id;};
    const auto end=[](GameState& g) {
        while(g.phase()==TurnPhase::awaiting_turn_end||g.phase()==TurnPhase::between_turns) g.continue_turn(*g.current_player());
    };
    const auto visit=[&](GameState& g) {
        g.advanced_relocate(b,at(17));g.roll_movement(b,DiceRoll{1,2});(void)g.resolve_no_action_landing(b);end(g);
    };
    const auto key=[&](SDL_Keycode code,bool repeat=false) {
        SDL_KeyboardEvent e{};e.key=code;e.repeat=repeat;
        return shell.keyboard(e);
    };
    shell.close();shell.controller.set_preferences({Speed::very_fast,false,false,0});
    auto tax=game;tax.advanced_relocate(a,at(1));tax.roll_movement(a,DiceRoll{1,2});
    for(const auto k:{SDLK_F,SDLK_P}) {
        shell.controller.replace_game(tax);shell.tick(0);shell.draw();
        const auto before=serialize_game(shell.controller.game());
        check(key(k,true)&&serialize_game(shell.controller.game())==before,"Repeated tax shortcut acted");
        check(key(k),"Tax shortcut unhandled");
        auto expected=tax;const auto charge=expected.resolve_tax_landing(a,k==SDLK_F?TaxChoice::flat:TaxChoice::percentage);
        check(serialize_game(shell.controller.game())==serialize_game(expected),"Tax shortcut selected wrong payment");
        shell.tick(0);
        const auto log_entry=std::string("Alice: ")+(k==SDLK_F?"Pay flat tax":"Pay percentage tax")+
            " - "+tax.board().currency()+std::to_string(charge.amount)+" paid";
        check(std::find(shell.game_log.begin(),shell.game_log.end(),log_entry)!=shell.game_log.end(),"Actual tax payment missing from game log");
    }
    auto jail=game;
    jail.roll_movement(a,DiceRoll{3,4});(void)jail.draw_card(a);end(jail);visit(jail);
    jail.advanced_relocate(a,at(27));jail.roll_movement(a,DiceRoll{1,2});end(jail);visit(jail);
    check(jail.player(a).jailed&&jail.player(a).jail_cards.size()==1,"Jail shortcut fixture failed");
    for(const auto k:{SDLK_R,SDLK_P,SDLK_C}) {
        shell.controller.replace_game(jail);shell.tick(0);shell.draw();
        const auto before=serialize_game(shell.controller.game());
        check(key(k,true)&&serialize_game(shell.controller.game())==before,"Repeated jail shortcut acted");
        check(key(k),"Jail shortcut unhandled");
        auto expected=jail;
        if(k==SDLK_R) (void)expected.roll_movement(a);
        if(k==SDLK_P) (void)expected.pay_jail_fine(a);
        if(k==SDLK_C) expected.use_jail_card(a,expected.player(a).jail_cards.front());
        check(serialize_game(shell.controller.game())==serialize_game(expected),"Jail shortcut selected wrong action");
        shell.tick(0);
    }
    auto poor=jail;poor.advanced_set_cash(a,0);
    shell.controller.replace_game(poor);shell.tick(0);shell.draw();
    const auto before=serialize_game(shell.controller.game());
    (void)key(SDLK_P);
    check(serialize_game(shell.controller.game())==before,"Unavailable jail fine shortcut acted");
    shell.restart();
}

void card_log_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    for(bool ai:{false,true}) for(auto kind:{DeckKind::chance,DeckKind::community_chest}) {
        SetupRules rules;rules.advanced_controls_enabled=true;
        rules.chance_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test Chance award",CardAction::collect_bank,50,0,{}}}};
        rules.community_chest_deck={CardEdition::custom,ShuffleMode::cycle,{{1,"Test Chest award",CardAction::collect_bank,100,0,{}}}};
        GameState game(make_us_board(),rules,{{"Drawer",ai?ControllerKind::predefined_ai:ControllerKind::human,
            ai?std::optional<std::string>{"normal"}:std::nullopt},{"Peer",ControllerKind::human,{}}},42);
        game.enable_transaction_windows();game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
        const auto roll=kind==DeckKind::chance?DiceRoll{3,4}:DiceRoll{1,1};
        const auto position=kind==DeckKind::chance?7U:2U;
        game.advanced_set_next_throw(a,roll);
        shell.controller.replace_game(std::move(game));shell.clear_presentation("Card log test");
        shell.controller.set_preferences({Speed::normal,true,false,0,false});
        shell.tick(0);
        if(!ai) {shell.dispatch(true);shell.tick(0);}
        const std::string expected=kind==DeckKind::chance?"Chance: Test Chance award":"Community Chest: Test Chest award";
        const auto count=[&] {return std::count_if(shell.game_log.begin(),shell.game_log.end(),
            [&](const auto& line){return line.find("Drawer: Draw card - "+expected)!=std::string::npos;});};
        const std::string landing="Drawer: Roll dice ("+std::to_string(roll.first)+" + "+std::to_string(roll.second)+") -> "+
            shell.controller.game().board().at_position(position).name;
        const auto landed=[&] {return std::count(shell.game_log.begin(),shell.game_log.end(),landing);};
        check(shell.controller.displayed_token()&&landed()==0&&count()==0&&!shell.card_view,"Card landing revealed during roll");
        const auto duration=position*movement_step_ms(Speed::normal);
        shell.tick(duration-1);
        check(landed()==0&&count()==0&&!shell.card_view,"Card destination or text revealed before landing");
        shell.tick(1);
        check(landed()==1,"Card landing missing from log at arrival");
        if(!shell.card_view) {check(count()==0,"Card text revealed before opening");shell.tick(300);}
        shell.draw();
        check(shell.card_text==expected,"Actual card description missing from turn presentation");
        check(count()==1,"Actual card description missing from game log");
        check(shell.controller.waiting_for_card_ack()&&shell.card_view.has_value(),"Missing card overlay");
        shell.draw(nullptr,false);
        {
            const auto card=retro::card_layout(retro::board_layout(shell.canvas).interior);
            std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> pixels(
                SDL_RenderReadPixels(shell.renderer,nullptr),SDL_DestroySurface);
            require(pixels!=nullptr);
            const auto sample=[&](float sx,float sy,SDL_Color expected_color) {
                const int x=static_cast<int>(sx*static_cast<float>(pixels->w)/static_cast<float>(shell.canvas.width));
                const int y=static_cast<int>(sy*static_cast<float>(pixels->h)/static_cast<float>(shell.canvas.height));
                Uint8 red{},green{},blue{},alpha{};
                require(SDL_ReadSurfacePixel(pixels.get(),x,y,&red,&green,&blue,&alpha));
                check(red==expected_color.r&&green==expected_color.g&&blue==expected_color.b,"Drawn card color incorrect");
            };
            const auto header=kind==DeckKind::chance?SDL_Color{224,130,37,255}:SDL_Color{229,193,40,255};
            const auto surface=kind==DeckKind::chance?SDL_Color{247,157,56,255}:SDL_Color{249,218,69,255};
            const auto control=kind==DeckKind::chance?SDL_Color{255,187,105,255}:SDL_Color{255,237,132,255};
            sample(card.header.x+4,card.header.y+4,header);
            sample(card.art.x+3,card.art.y+3,surface);
            sample(card.body.x+card.body.w-5,card.body.y+card.body.h-5,control);
            sample(card.acknowledge.x+card.acknowledge.w-5,card.acknowledge.y+5,control);
        }
        const auto bytes=serialize_game(shell.controller.game());
        shell.tick(10000);shell.draw();check(count()==1,"Card log duplicated");
        check(serialize_game(shell.controller.game())==bytes,"Card reading advanced gameplay");
        SDL_KeyboardEvent key{};key.key=SDLK_SPACE;key.repeat=true;
        check(shell.keyboard(key)&&shell.controller.waiting_for_card_ack(),"Repeated key acknowledged card");
        key.repeat=false;check(shell.keyboard(key)&&!shell.controller.waiting_for_card_ack(),"Space did not acknowledge card");
        check(serialize_game(shell.controller.game())==bytes,"Acknowledgment also advanced turn");
    }
    shell.restart();
}

void fast_mode_smoke(Shell& shell) {
    shell.close();
    SetupRules rules;rules.starting_cash=20000;
    GameState game(make_us_board(),rules,{{"AI 1",ControllerKind::predefined_ai,"normal"},
        {"AI 2",ControllerKind::predefined_ai,"normal"}},123);
    shell.controller.replace_game(std::move(game));shell.clear_presentation("Fast Mode test");
    const auto original=shell.controller.preferences();
    shell.command(Command::fast_mode);
    check(shell.controller.fast_mode(),"Fast Mode toggle failed");
    for(unsigned i=0;i<200&&shell.controller.game().completed_moves()<10;++i) shell.fast_batch();
    check(shell.controller.game().completed_moves()>=10,"Fast Mode stalled on AI play");
    shell.command(Command::pause);
    const auto moves=shell.controller.game().completed_moves();
    shell.fast_batch();
    check(shell.controller.game().completed_moves()==moves,"Fast Mode ignored pause request");
    shell.command(Command::pause);
    shell.command(Command::fast_mode);
    check(!shell.controller.fast_mode()&&shell.controller.preferences().sound==original.sound&&
        shell.controller.preferences().ai_delay_ms==original.ai_delay_ms,"Fast Mode lost previous preferences");
    shell.restart();
}
void victory_smoke(Shell& shell) {
    const auto fixture=[] {
        GameState g(make_us_board(),{},{{"Loser",ControllerKind::human,{}},{"Winner",ControllerKind::human,{}}},42);
        g.roll_for_order(static_cast<PlayerId>(1),DiceRoll{5,6});
        g.roll_for_order(static_cast<PlayerId>(2),DiceRoll{1,2});
        g.resign(static_cast<PlayerId>(1),true);
        return g;
    };
    shell.controller.replace_game(fixture());shell.clear_presentation("Victory test");
    shell.tick(0);shell.draw();
    check(shell.modal==Modal::victory,"Victory dialog not shown");
    const auto area=retro::board_layout(shell.canvas).interior;
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=area.x+30;click.button.y=area.y+area.h-30;
    shell.draw(&click);
    check(shell.controller.game().solo_playing()&&shell.modal==Modal::none,"Continue Playing did not enter solo mode");
    shell.tick(0);check(shell.modal==Modal::none,"Victory dialog reopened in solo play");
    shell.menu_action(0,6);shell.draw();
    check(shell.modal==Modal::victory,"End solo play did not open result");
    click.button.x=area.x+area.w-30;shell.draw(&click);
    check(shell.controller.game().phase()==TurnPhase::finished&&shell.modal==Modal::none,"End Game did not finish solo play");
    shell.restart();
}
void reliability_smoke(Shell& shell) {
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    const auto original_root=shell.save_root;
    const auto original_auto=shell.settings.autosave;
    const auto dir=std::filesystem::temp_directory_path()/("monopoly-reliability-"+std::to_string(new_game_seed()));
    check(std::filesystem::create_directory(dir),"Reliability temp directory");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);}} cleanup{dir};
    shell.save_root=dir/"saves";shell.settings.autosave=false;
    SetupRules rules;rules.advanced_controls_enabled=true;
    GameState game(make_us_board(),rules,{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},42);
    game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    game.advanced_relocate(a,game.board().at_position(39).id);
    game.advanced_set_cash(a,std::numeric_limits<Money>::max());
    game.advanced_set_next_throw(a,DiceRoll{1,2});
    shell.controller.replace_game(game);shell.clear_presentation("Overflow recovery test");shell.started=true;
    shell.tick(0);
    const auto before=serialize_game(shell.controller.game());
    shell.dispatch(true);
    check(shell.recovery_mode&&shell.controller.paused()&&shell.modal==Modal::notice,"Overflow did not enter recovery");
    shell.tick(10000);shell.fast_batch();shell.draw();
    check(serialize_game(shell.controller.game())==before,"Overflow mutated game");
    shell.write_current(shell.save_root/"recovery.mretro");
    check(serialize_game(load_session(shell.save_root/"recovery.mretro").game)==before,"Recovery save not restorable");

    // A temporarily obstructed history directory must not permanently lose a result.
    GameState ended(make_us_board(),{},{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},43);
    ended.roll_for_order(a,DiceRoll{5,6});ended.roll_for_order(b,DiceRoll{1,2});ended.resign(a,true);
    shell.controller.replace_game(ended);shell.clear_presentation("History retry test");
    {std::ofstream blocker(dir/"history");blocker<<"blocked";}
    shell.capture_history();
    check(!shell.history_recorded&&!shell.history_error.empty(),"History failure incorrectly marked complete");
    std::filesystem::remove(dir/"history");shell.history_retry_at=0;shell.capture_history();
    check(shell.history_recorded&&std::filesystem::exists(history_path(dir/"history",ended.initial_seed())),"History retry did not publish");

    // Short/long card typography is exercised at all supported logical sizes;
    // pathological custom text uses the scrollable fallback rather than clipping.
    for(const auto dimensions:{retro::Canvas{640,480},retro::Canvas{800,600},retro::Canvas{1066,600}}) {
        const auto card=retro::card_layout(retro::board_layout(dimensions).interior);
        shell.ui.begin(nullptr);
        check(retro::fit_card_text(shell.ui,card.body,"Collect $50",retro::ink),"Short card did not fit");
        check(!retro::fit_card_text(shell.ui,card.body,std::string(1024,'X'),retro::ink),"Long card did not fall back");
        shell.ui.end();
    }
    shell.save_root=original_root;shell.settings.autosave=original_auto;shell.restart();
}
void statistics_smoke(Shell& shell) {
    shell.restart();
    shell.menu_action(4,0);shell.draw();
    check(shell.modal==Modal::current_statistics,"Current statistics unavailable");
    shell.stats_player=1;shell.draw();shell.close();
    shell.menu_action(4,1);shell.draw();
    check(shell.modal==Modal::historical_statistics,"Historical statistics unavailable");
    shell.history_category=1;shell.draw();shell.close();
    shell.menu_action(4,2);shell.draw();
    check(shell.modal==Modal::game_history,"Game history unavailable");
    shell.close();
}
void live_rules_smoke(Shell& shell) {
    shell.close();
    GameState game(make_us_board(),{},{{"Winner",ControllerKind::human,{}},
        {"Loser",ControllerKind::human,{}}},42);
    game.roll_for_order(static_cast<PlayerId>(1),DiceRoll{1,2});
    game.roll_for_order(static_cast<PlayerId>(2),DiceRoll{5,6});
    game.resign(static_cast<PlayerId>(2),true);
    if(!game.solo_playing()) game.continue_solo();
    shell.controller.replace_game(std::move(game));shell.clear_presentation("Live rules test");
    shell.victory_acknowledged=true;
    shell.controller.set_fast_mode(true);
    const auto original=serialize_game(shell.controller.game());
    const auto competitive=shell.controller.game().competitive_result();
    shell.menu_action(1,4);
    check(shell.modal==Modal::edit_rules,"Rule editor menu did not open");
    const auto fields=shell.live_rule_fields();
    check(!shell.editable_rule(*fields.front()),"Setup-only field editable");
    const auto it=std::find_if(fields.begin(),fields.end(),[](const auto* f){return f->id==RuleId::free_parking_fixed_reward;});
    check(it!=fields.end(),"Missing parking reward");
    shell.rule_selection=static_cast<std::size_t>(it-fields.begin());shell.refresh_rule_value();
    shell.rule_value="5000";shell.review_live_rules();shell.draw();
    check(shell.rule_preview.has_value(),"Rule review failed");
    check(serialize_game(shell.controller.game())==original,"Review changed live game");
    shell.command(Command::cancel);
    check(shell.modal==Modal::edit_rules&&!shell.rule_preview,"Cancel review did not return to editor");
    shell.command(Command::cancel);
    check(shell.modal==Modal::none&&serialize_game(shell.controller.game())==original,"Cancel mutated game");
    shell.menu_action(1,4);shell.rule_selection=static_cast<std::size_t>(it-fields.begin());
    shell.refresh_rule_value();shell.rule_value="5000";shell.review_live_rules();
    const auto area=retro::board_layout(shell.canvas).interior;
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=area.x+area.w-35;click.button.y=area.y+area.h-25;
    shell.draw(&click);
    check(shell.modal==Modal::none&&shell.controller.game().rules().free_parking_fixed_reward==5000,
        "Rule confirmation did not apply");
    check(shell.controller.game().competitive_result()->outcome.winner==competitive->outcome.winner&&
        shell.controller.game().competitive_result()->audit_entries==competitive->audit_entries&&shell.controller.fast_mode(),
        "Rule change altered competitive snapshot or pacing");
    shell.controller.set_fast_mode(false);
    // Starting-order decisions must not be interrupted by the editor.
    shell.restart();shell.menu_action(1,4);
    check(shell.pending_rule_editor&&shell.modal==Modal::none,"Unsafe edit did not queue");
    shell.menu_action(1,4);
    check(!shell.pending_rule_editor,"Queued rule edit not cancellable");
    GameState ai(make_us_board(),{},{{"AI 1",ControllerKind::predefined_ai,"normal"},
        {"AI 2",ControllerKind::predefined_ai,"normal"}},42);
    shell.controller.replace_game(std::move(ai));shell.clear_presentation("Queued edit");
    shell.controller.set_fast_mode(true);shell.menu_action(1,4);
    for(unsigned i=0;i<100&&shell.modal==Modal::none;++i) shell.fast_batch();
    check(shell.modal==Modal::edit_rules&&shell.controller.can_edit_rules()&&!shell.pending_rule_editor,
        "Fast Mode did not stop at a safe pre-roll boundary");
    const auto held=serialize_game(shell.controller.game());
    shell.fast_batch();shell.tick(1000);
    check(serialize_game(shell.controller.game())==held,"Game progressed while rule editor was open");
    shell.close();shell.controller.set_fast_mode(false);shell.restart();
}
void financial_listing_smoke(Shell& shell) {
    for(const bool complete_required:{true,false}) {
        SetupRules rules;rules.starting_deeds_per_player=14;rules.require_complete_group=complete_required;
        GameState game(make_us_board(),rules,{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},42);
        const auto a=game.players()[0].id,b=game.players()[1].id;
        game.enable_transaction_windows();
        game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
        shell.controller.replace_game(std::move(game));shell.clear_presentation("Financial listing");
        shell.tick(0);shell.transaction_request(TransactionKind::mortgage);
        check(shell.financial_deeds.size()==14,"Mortgage list omitted an owned deed");
        const auto& board=shell.controller.game().board();
        check(std::is_sorted(shell.financial_deeds.begin(),shell.financial_deeds.end(),[&](SpaceId x,SpaceId y) {
            return board.by_id(x).deed->group<board.by_id(y).deed->group;
        }),"Mortgage deeds not grouped by color, railroad and utility");
        shell.close();shell.transaction_request(TransactionKind::construction);
        std::size_t expected=0;
        for(const auto& space:board.spaces()) {
            if(space.kind!=SpaceKind::street||shell.controller.game().property(space.id).owner!=a) continue;
            const bool complete=std::none_of(board.spaces().begin(),board.spaces().end(),[&](const auto& peer) {
                return peer.deed&&peer.deed->group==space.deed->group&&shell.controller.game().property(peer.id).owner!=a;
            });
            if(complete||!complete_required) ++expected;
        }
        check(shell.financial_deeds.size()==expected,"Construction list includes incomplete sets or excludes legal streets");
        shell.draw();shell.close();
    }
    shell.restart();
}

void integration_smoke(Shell& shell) {
    SetupRules rules;rules.advanced_controls_enabled=true;
    GameState game(make_us_board(),rules,{{"Human",ControllerKind::human,{}},{"AI",ControllerKind::predefined_ai,"normal"}},42);
    const auto a=game.players()[0].id,b=game.players()[1].id;
    game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    shell.controller.replace_game(std::move(game));shell.clear_presentation("Integration smoke");
    shell.menu_action(1,3);check(shell.modal==Modal::advanced,"Advanced controls unavailable");
    shell.draw();shell.advanced_value="3100";shell.apply_advanced_field();
    check(shell.controller.game().player(a).cash==3100&&shell.dirty,"Advanced cash edit not applied");
    const auto original=serialize_game(shell.controller.game());
    shell.advanced_value="-1";shell.apply_advanced_field();
    check(serialize_game(shell.controller.game())==original,"Invalid advanced edit changed game");
    shell.advanced_field=13;shell.refresh_advanced_value();shell.apply_advanced_field();
    check(shell.advanced_confirm&&serialize_game(shell.controller.game())==original,"Elimination not confirmed");
    shell.command(Command::cancel);
    check(serialize_game(shell.controller.game())==original,"Cancel changed game");
    shell.menu_action(2,2);check(shell.modal==Modal::ai_configuration,"AI configuration unavailable");shell.draw();shell.close();
    shell.menu_action(6,0);check(shell.modal==Modal::current_rules,"Rules help unavailable");shell.draw();shell.close();
    shell.menu_action(6,2);check(shell.modal==Modal::cheating_help,"Cheating help unavailable");shell.draw();shell.close();
    shell.menu_action(0,9);check(shell.modal==Modal::resign,"Resignation unavailable");shell.draw();
    shell.command(Command::cancel);
    check(serialize_game(shell.controller.game())==original,"Resign cancel changed game");
    shell.restart();shell.menu_action(1,3);
    check(shell.modal==Modal::notice&&!shell.pending_advanced_editor,"Unauthorized advanced editor opened");
    shell.close();
}

void save_management_smoke(Shell& shell) {
    const auto root=std::filesystem::temp_directory_path()/("monopoly-save-"+std::to_string(SDL_GetPerformanceCounter()));
    check(std::filesystem::create_directory(root),"Cannot create saves test directory");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);}} cleanup{root};
    const auto original_root=shell.save_root;const auto original_auto=shell.settings.autosave;
    shell.save_root=root;shell.settings.autosave=true;
    shell.restart();shell.appearance.colors={2,1,0,3,4,5};
    shell.appearance.shapes={1,0,2,3,4,5};shell.session_elapsed=123456;
    const auto bytes=serialize_game(shell.controller.game());
    shell.command(Command::save_as);
    check(shell.modal==Modal::save_browser&&shell.saving,"Save As did not open browser");
    shell.save_name="Test / game";shell.draw();
    const auto path=retro::named_save_path(root,shell.save_name);
    const auto area=retro::board_layout(shell.canvas).interior;
    SDL_Event click{};click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=area.x+area.w-28;click.button.y=area.y+area.h-24;
    shell.draw(&click);
    check(shell.modal==Modal::none&&std::filesystem::exists(path)&&!shell.dirty,"Named save not written");
    const auto saved=load_session(path);
    check(serialize_game(saved.game)==bytes&&saved.presentation.elapsed_ms==123456&&
        saved.presentation.colors[0]==2&&saved.presentation.shapes[0]==1,"Save lost game or presentation state");
    shell.dirty=true;
    const auto recovery=shell.write_update_recovery();
    check(recovery!=path&&std::filesystem::exists(recovery)&&shell.dirty&&shell.current_save==path,
        "Update recovery changed active save tracking");
    const auto recovered=load_session(recovery);
    check(serialize_game(recovered.game)==bytes&&recovered.presentation.elapsed_ms==123456&&
        recovered.presentation.colors[0]==2&&recovered.presentation.shapes[0]==1&&
        serialize_game(load_session(path).game)==bytes,"Update recovery lost state or overwrote manual save");
    shell.save_root.clear();
    bool rejected=false;
    try {shell.write_update_recovery();} catch(const SaveError&) {rejected=true;}
    shell.save_root=root;
    check(rejected&&shell.dirty&&serialize_game(shell.controller.game())==bytes,
        "Update recovery failure did not preserve live game");
    shell.dirty=false;
    shell.command(Command::save);
    check(shell.modal==Modal::save_confirm,"Overwrite not confirmed");
    shell.command(Command::cancel);check(shell.modal==Modal::none,"Overwrite cancel did not return");
    shell.command(Command::quick_save);
    check(std::filesystem::exists(root/"quick.mretro"),"Quick save missing");
    shell.command(Command::quick_save);check(shell.modal==Modal::save_confirm,"Quick overwrite unconfirmed");
    shell.confirm_file_operation();
    shell.dirty=true;shell.command(Command::new_game);
    check(shell.modal==Modal::unsaved,"New game did not prompt to save");
    shell.command(Command::cancel);
    check(shell.modal==Modal::none&&shell.dirty&&serialize_game(shell.controller.game())==bytes,"Cancel lost live game");
    shell.command(Command::quick_load);
    check(shell.modal==Modal::unsaved,"Quick Load did not guard unsaved game");
    shell.after_save.reset();shell.cancel_file_dialog();
    shell.dirty=false;shell.command(Command::quick_load);
    check(shell.modal==Modal::none&&serialize_game(shell.controller.game())==bytes&&!shell.dirty,
        "Quick Load changed engine state");
    // A failed load never replaces the authoritative live state.
    const auto corrupt=retro::named_save_path(root,"Broken");
    {std::ofstream file(corrupt,std::ios::binary);file<<"broken";}
    shell.open_save_browser(false);shell.load_path(corrupt);
    check(shell.modal==Modal::save_browser&&!shell.save_status.empty()&&serialize_game(shell.controller.game())==bytes,
        "Corrupt save changed live game");
    shell.confirmed_path=corrupt;shell.delete_confirmation=true;shell.confirm_from_browser=true;
    shell.show(Modal::save_confirm);shell.command(Command::cancel);
    check(std::filesystem::exists(corrupt),"Cancelled deletion removed file");
    shell.show(Modal::save_confirm);shell.confirm_file_operation();
    check(!std::filesystem::exists(corrupt),"Confirmed deletion failed");
    shell.close();
    GameState game(make_us_board(),{},{{"A",ControllerKind::human,{}},{"B",ControllerKind::human,{}}},42);
    const auto a=static_cast<PlayerId>(1),b=static_cast<PlayerId>(2);
    game.roll_for_order(a,DiceRoll{5,6});game.roll_for_order(b,DiceRoll{1,2});
    game.roll_movement(a,DiceRoll{1,2});game.purchase_landing(a,game.preview_purchase(a));
    shell.controller.replace_game(std::move(game));shell.clear_presentation("Autosave test");shell.reset_save_tracking();
    shell.last_auto_move=0;shell.maybe_autosave();
    check(std::filesystem::exists(root/"autosave.mretro"),"Completed turn not autosaved");
    check(serialize_game(load_session(path).game)==bytes,"Autosave overwrote manual save");
    shell.started=false;shell.dirty=false;shell.show(Modal::startup);shell.draw();
    shell.request_file(FileAction::continue_game);
    check(shell.started&&shell.modal==Modal::none,"Startup Continue did not load");
    shell.save_root=original_root;shell.settings.autosave=original_auto;shell.restart();
}
void setup_smoke(Shell& shell) {
    const auto overview=retro::current_rule_overview(SetupRules{});
    for(const auto& heading:Shell::rule_categories()) {
        const auto it=std::find(overview.begin(),overview.end(),heading);
        check(it!=overview.end()&&std::next(it)!=overview.end()&&std::next(it)->empty(),
            "Rule category heading or spacing missing");
    }
    for(const auto& field:retro::rule_fields()) {
        const auto line=field.label+": "+field.get(SetupRules{});
        check(std::count(overview.begin(),overview.end(),line)==1,"Rule overview omitted or duplicated a field");
    }
    const auto paragraphs=retro::rent_evasion_help(5);
    check(std::count(paragraphs.begin(),paragraphs.end(),std::string{})>=5,
        "Rent evasion help lacks paragraph spacing");
    // Every stable engine rule ID is represented by the setup editor.
    for(const auto& descriptor:rule_catalog()) check(std::any_of(retro::rule_fields().begin(),retro::rule_fields().end(),
        [&](const auto& field){return field.id==descriptor.id;}),"Missing rule editor field");
    retro::NewGameDraft draft;draft.lineup.board=1;draft.lineup.count=6;
    draft.lineup.seats[1].personality=1;
    draft.lineup.seats[1].name="Named AI";
    for(auto& seat:draft.lineup.seats) seat.automatic_name=false;
    std::swap(draft.lineup.seats[0].color,draft.lineup.seats[1].color);
    const auto game=draft.build();
    check(game.players().size()==6&&game.board().profile_id()=="uk-classic","Six-player UK setup");
    check(game.players()[1].setup.name=="Named AI"&&game.players()[1].personality->difficulty==AiDifficulty::easy,
        "Easy AI type did not use Easy strategy");
    const auto random=draft.build(1234);
    check(serialize_game(random)==serialize_game(draft.build(1234)),"Random AI selection not deterministic for a fixed game seed");
    std::set<AiDifficulty> random_levels;
    for(std::uint64_t seed=1;seed<=12;++seed) {
        const auto generated=draft.build(seed);
        random_levels.insert(generated.players()[2].personality->difficulty);
    }
    check(random_levels.size()==3,"Random AI did not vary strategic difficulty");
    auto custom=draft;
    auto& custom_seat=custom.lineup.seats[1];
    custom_seat.personality=5;
    custom_seat.custom_profile.personality.difficulty=AiDifficulty::hard;
    std::swap(custom_seat.custom_profile.personality.preferences[0],custom_seat.custom_profile.personality.preferences[1]);
    custom_seat.custom_profile.settings.sell_willingness=44;
    custom_seat.custom_profile.settings.unmortgage=false;
    custom_seat.custom_profile.settings.observant=73;
    custom_seat.custom_profile.settings.cheat_probability=8;
    const auto custom_game=custom.build(123);
    const auto& configured=custom_game.players()[1];
    check(configured.custom_ai&&configured.personality==custom_seat.custom_profile.personality&&
        configured.advanced==custom_seat.custom_profile.settings&&signed_luck(configured.advanced)==0,
        "Custom AI traits not applied");
    check(serialize_game(deserialize_game(serialize_game(custom_game)))==serialize_game(custom_game),"Custom AI save roundtrip");
    for(std::size_t type=1;type<=4;++type) {
        auto preset=draft;preset.lineup.seats[1].personality=type;
        const auto resolved=preset.build(123);
        const auto& player=resolved.players()[1];
        check(player.personality->difficulty==(type==4?AiDifficulty::normal:static_cast<AiDifficulty>(type-1))&&
            player.advanced.stupid==(type==4)&&!player.custom_ai,"AI preset mapped incorrectly");
    }
    check(draft.appearance().colors[0]==1,"Selected appearance");
    auto initial=draft;initial.rules.advanced_controls_enabled=true;
    initial.initial_overrides[0][0]="2300";initial.initial_overrides[0][1]="5";
    initial.initial_overrides[0][2]="2+3";initial.initial_overrides[0][3]="-50";
    initial.initial_overrides[1][4]="1";
    const auto customized=initial.build();
    check(customized.players()[0].cash==2300&&signed_luck(customized.players()[0].advanced)==-50&&
        customized.players()[0].next_throw==DiceRoll{2,3}&&customized.players()[1].advanced.never_sell,
        "Initial advanced settings not applied");
    check(serialize_game(deserialize_game(serialize_game(customized)))==serialize_game(customized),"Initial advanced save not readable");
    initial.rules.advanced_controls_enabled=false;
    check(initial.build().players()[0].cash==1500&&signed_luck(initial.build().players()[0].advanced)==0,
        "Unauthorized initial overrides took effect");
    auto invalid=draft;invalid.rules.bank_budget=1;
    bool rejected=false;try {(void)invalid.build();}catch(const std::exception&){rejected=true;}
    check(rejected,"Invalid funding accepted");
    invalid=draft;invalid.rules.cheating_enabled=true;invalid.lineup.seats[1].control=0;
    rejected=false;try {(void)invalid.build();}catch(const std::exception&){rejected=true;}
    check(rejected,"Multi-human cheating accepted");
    auto independent=make_rule_preset(RulePreset::modern).rules;
    auto change=independent;change.starting_cash=2300;change.jail_fine=123;
    retro::copy_category(independent,change,retro::RuleCategory::economics);
    check(independent.starting_cash==2300&&independent.jail_fine!=123,"Category copy overwrote unrelated rules");

    const auto dir=std::filesystem::temp_directory_path()/("monopoly-setup-"+std::to_string(SDL_GetPerformanceCounter()));
    check(std::filesystem::create_directory(dir),"Setup temp directory");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);}} cleanup{dir};
    retro::save_profiles({{7,"Alice",2,3},{8,"Bob",1,0}},dir/"profiles.cfg");
    check(retro::load_profiles(dir/"profiles.cfg")==std::vector<retro::HumanProfile>{{7,"Alice",2,3},{8,"Bob",1,0}},"Profile persistence");
    const auto profile_file=dir/"registry-test.cfg";
    {std::ofstream old(profile_file);old<<"profiles-1\n9 \"Legacy\" 1 2\n";}
    auto legacy=retro::load_profiles(profile_file);
    check(legacy==std::vector<retro::HumanProfile>{{9,"Legacy",1,2}},"Version-one profile migration");
    auto updated=legacy.front();updated.name="Renamed";updated.color=4;
    retro::update_profile(profile_file,updated);
    check(retro::load_profiles(profile_file)==std::vector<retro::HumanProfile>{updated},"Profile edit changed identity");
    retro::delete_profile(profile_file,9);
    check(retro::load_profiles(profile_file).empty(),"Profile deletion failed");
    const auto created=retro::create_profile(profile_file,{0,"Replacement",2,3});
    check(created.id==10,"Deleted profile ID was reused");
    retro::delete_profile(profile_file,10);
    check(retro::create_profile(profile_file,{0,"Next",0,0}).id==11,"Empty registry reused profile ID");
    auto profiled=draft;profiled.lineup.seats[0].profile_id=7;
    check(profiled.build().players()[0].setup.human_profile_id==7,"Profile ID not passed to engine");
    auto random_lineup=retro::factory_lineup();
    for(std::size_t i=1;i<random_lineup.seats.size();++i) for(std::size_t j=0;j<i;++j)
        check(random_lineup.seats[i].name!=random_lineup.seats[j].name,"Generated duplicate AI name");
    retro::save_lineup(custom.lineup,dir/"custom-lineup.cfg");
    check(retro::load_lineup(dir/"custom-lineup.cfg")==custom.lineup,"Custom AI lineup roundtrip");
    {
        std::ofstream old(dir/"old-lineup.cfg");
        old<<"lineup-2 1 6\n";
        for(std::size_t i=0;i<draft.lineup.seats.size();++i) {
            const auto& seat=draft.lineup.seats[i];
            old<<std::quoted(seat.name)<<' '<<seat.control<<' '<<(i==1?3:0)<<" 0 "<<seat.color<<' '<<seat.shape<<' '<<seat.profile_id<<" 0\n";
        }
    }
    check(retro::load_lineup(dir/"old-lineup.cfg").seats[1].personality==1,"Legacy lineup level override not migrated");
    retro::save_lineup(draft.lineup,dir/"lineup.cfg");
    check(retro::load_lineup(dir/"lineup.cfg")==draft.lineup,"Lineup roundtrip");
    draft.lineup.count=4;retro::save_lineup(draft.lineup,dir/"lineup.cfg");
    check(retro::load_lineup(dir/"lineup.cfg").count==4,"Lineup replacement");
    save_rule_configuration({"Local Default",independent},dir/"local-default.rules");
    retro::NewGameScreen screen(dir);screen.open();
    check(screen.draft().lineup==draft.lineup&&screen.draft().rules.starting_cash==2300,"Independent defaults load");

    auto& ui=shell.ui;
    const retro::Canvas canvas{800,600};
    const auto layout=retro::board_layout(canvas);
    const float area_w=std::min(static_cast<float>(canvas.width)-18,std::max(620.0F,layout.interior.w-8));
    const float area_h=std::min(static_cast<float>(canvas.height)-24,std::max(432.0F,layout.interior.h-8));
    const float left=(static_cast<float>(canvas.width)-area_w)/2+12;
    const float top=(static_cast<float>(canvas.height)-area_h)/2;
    const float w=area_w-24,preset_y=top+30+31+18+6*26+5;
    const auto frame=[&](const SDL_Event* event=nullptr){
        ui.begin(event);ui.clear();const auto result=screen.draw(ui,canvas);ui.end();return result;
    };
    const auto click=[&](float x,float y){
        SDL_Event event{};event.type=SDL_EVENT_MOUSE_BUTTON_DOWN;event.button.button=SDL_BUTTON_LEFT;event.button.x=x;event.button.y=y;
        return frame(&event);
    };
    // Custom AI is configured directly from the single type selector, with
    // preference order and behavior saved only after confirmation.
    {
        const auto custom_dir=dir/"custom-ui";
        std::filesystem::create_directories(custom_dir);
        auto lineup=draft.lineup;lineup.seats[1].personality=2;
        retro::save_lineup(lineup,custom_dir/"lineup.cfg");
        retro::NewGameScreen editor(custom_dir);editor.open();
        ui.reset_focus();
        const auto cframe=[&](const SDL_Event* event=nullptr) {
            ui.begin(event);ui.clear();auto result=editor.draw(ui,canvas);ui.end();return result;
        };
        const auto cclick=[&](float x,float y) {
            SDL_Event e{};e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.button=SDL_BUTTON_LEFT;e.button.x=x;e.button.y=y;
            return cframe(&e);
        };
        const float ai_left=left+w*0.44F+1,row_y=top+30+31+18+26;
        (void)cframe();(void)cclick(ai_left+15,row_y+10);
        (void)cclick(ai_left+15,row_y+24+5*22+10);
        check(editor.draft().lineup.seats[1].personality==5,"Custom AI type not selected");
        (void)cframe();
        const float edit_button=left+w*0.77F-30;
        (void)cclick(edit_button,row_y+10);(void)cframe();
        const float custom_y=top+32,custom_right=left+(w-12)/2+12;
        SDL_Event hover{};hover.type=SDL_EVENT_MOUSE_MOTION;
        hover.motion.x=custom_right+8;hover.motion.y=custom_y+155;
        (void)cframe(&hover);
        check(ui.help().find("0 refuses cash-only sales")!=std::string_view::npos,"Sale willingness hover help missing");
        (void)cclick(custom_right+8,custom_y+155);
        hover.motion.x=left;hover.motion.y=top;
        (void)cframe(&hover);
        check(ui.help().find("0 refuses cash-only sales")!=std::string_view::npos,"Sale willingness keyboard-focus help missing");
        (void)cclick(custom_right+8,custom_y+75+8); // Never sell
        (void)cclick(left+(w-12)/2*0.75F,top+area_h-32-70+10); // Move first preference down
        (void)cclick(left+20,top+area_h-32+10);
        const auto& profile=editor.draft().lineup.seats[1].custom_profile;
        check(profile.settings.never_sell&&profile.personality.preferences.front()==GroupId::light_blue,
            "Custom AI edit or preference order did not apply");
        editor.remember();
        check(retro::load_lineup(custom_dir/"lineup.cfg").seats[1].custom_profile==profile,"Custom UI changes not remembered");
        (void)cframe();(void)cclick(edit_button,row_y+10);(void)cframe();
        (void)cclick(custom_right+8,custom_y+75+8);
        (void)cclick(left+w*0.84F,top+area_h-32+10);
        check(editor.draft().lineup.seats[1].custom_profile.settings.never_sell,"Cancel changed custom AI");
        ui.reset_focus();
    }
    // Profile workflow: visible current association, explicit use, rename,
    // deletion confirmation/cancel, and guest fallback on reopening.
    {
        const auto profile_dir=dir/"profile-ui";
        std::filesystem::create_directories(profile_dir);
        auto lineup=draft.lineup;lineup.seats[0].name="Alice Profile";lineup.seats[0].profile_id=7;
        retro::save_lineup(lineup,profile_dir/"lineup.cfg");
        retro::save_profiles({{7,"Alice Profile",2,3},{8,"Bob Profile",1,0}},profile_dir/"profiles.cfg");
        retro::NewGameScreen manager(profile_dir);manager.open();
        const auto pframe=[&](const SDL_Event* event=nullptr) {
            ui.begin(event);ui.clear();auto result=manager.draw(ui,canvas);ui.end();return result;
        };
        const auto pclick=[&](float x,float y) {
            SDL_Event event{};event.type=SDL_EVENT_MOUSE_BUTTON_DOWN;event.button.button=SDL_BUTTON_LEFT;
            event.button.x=x;event.button.y=y;return pframe(&event);
        };
        const float name_button=left+w*0.29F-25,row_y=top+30+31+18+10;
        const float footer=top+area_h-34,actions=footer-72;
        const float list_y=top+36+22+9;
        (void)pframe();(void)pclick(name_button,row_y);(void)pframe();
        (void)pclick(left+25,footer+12); // current profile selected by default
        check(manager.draft().lineup.seats[0].profile_id==7,"Current profile was not preselected");
        (void)pframe();(void)pclick(name_button,row_y);(void)pframe();
        (void)pclick(left+20,list_y+44); // Bob
        (void)pclick(left+25,footer+12);
        check(manager.draft().lineup.seats[0].profile_id==8&&manager.draft().lineup.seats[0].name=="Bob Profile","Profile selection mismatch");
        check(manager.draft().build().players()[0].setup.human_profile_id==8,"Selected ID not used by game");
        (void)pframe();(void)pclick(name_button,row_y);(void)pframe();
        (void)pclick(left+w/2,actions+12);(void)pframe(); // edit selected
        (void)pclick(left+100,top+36+39);
        SDL_Event select_all{};select_all.type=SDL_EVENT_KEY_DOWN;select_all.key.key=SDLK_A;select_all.key.mod=SDL_KMOD_CTRL;
        (void)pframe(&select_all);
        SDL_Event new_name{};new_name.type=SDL_EVENT_TEXT_INPUT;new_name.text.text="Robert Profile";(void)pframe(&new_name);
        (void)pclick(left+25,footer+12);(void)pframe();
        check(manager.draft().lineup.seats[0].profile_id==8&&manager.draft().lineup.seats[0].name=="Robert Profile","Renaming detached profile");
        manager.remember(); // persist the linked ID before deleting it
        (void)pclick(left+w*0.83F,actions+12);(void)pframe();
        (void)pclick(left+w*0.75F,footer+12);(void)pframe(); // cancel deletion
        check(retro::load_profiles(profile_dir/"profiles.cfg").size()==2,"Cancel deleted profile");
        (void)pclick(left+w*0.83F,actions+12);(void)pframe();
        (void)pclick(left+25,footer+12);(void)pframe();
        check(manager.draft().lineup.seats[0].profile_id==0,"Deleted profile still linked");
        check(retro::load_profiles(profile_dir/"profiles.cfg").size()==1,"Confirmed deletion not persisted");
        manager.open(); // remembered file still has the deleted ID
        check(manager.draft().lineup.seats[0].profile_id==0,"Deleted profile was restored on reopening");
        manager.open_profiles();(void)pframe();
        check(pclick(left+w/2,footer+12)==retro::NewGameScreen::Result::cancel,"Standalone profile manager did not close");
    }
    const float edit_y=top+area_h-122,bottom=top+area_h-32;
    const auto open_cards=[&] {(void)frame();(void)click(left+3*(w-12)/4+15,preset_y+33+10);(void)frame();};
    const auto edition_row=[&](bool chest){(void)click(left+20,top+33+(chest?44:0)+10);};
    const auto next_edition=[&]{(void)click(left+20,edit_y+27);};
    const auto previous_edition=[&]{SDL_Event e{};e.type=SDL_EVENT_KEY_DOWN;e.key.key=SDLK_LEFT;(void)frame(&e);};
    const auto accept_cards=[&]{(void)click(left+20,bottom+10);(void)frame();};
    for(bool chest:{false,true}) {
        open_cards();edition_row(chest);
        // Factory/default edition is Original: three mouse presses must
        // wrap past Latest without attempting unavailable Custom.
        next_edition();next_edition();next_edition();accept_cards();
        const auto edition=[&]{return chest?screen.draft().rules.community_chest_deck.edition:screen.draft().rules.chance_deck.edition;};
        check(edition()==CardEdition::original,"Built-in deck forward cycle stuck");
        open_cards();edition_row(chest);next_edition();previous_edition();previous_edition();accept_cards();
        check(edition()==CardEdition::latest,"Built-in deck backward cycle stuck");
        open_cards();edition_row(chest);next_edition();accept_cards();
        check(edition()==CardEdition::original,"Built-in deck Latest did not wrap");
    }
    (void)frame();
    (void)click(left+20,preset_y+33+10); // economic category
    (void)frame();
    (void)click(left+20,edit_y+27);
    SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;key.key.key=SDLK_A;key.key.mod=SDL_KMOD_CTRL;
    (void)frame(&key);
    SDL_Event input{};input.type=SDL_EVENT_TEXT_INPUT;input.text.text="2600";(void)frame(&input);
    (void)click(left+w*0.82F,bottom+10); // save category only
    check(load_rule_configuration(dir/"local-default.rules").rules.starting_cash==2600,"Category default save");
    check(load_rule_configuration(dir/"local-default.rules").rules.jail_fine==independent.jail_fine,"Category default changed unrelated rules");
    (void)click(left+w*0.35F,bottom+10); // cancel transaction
    check(screen.draft().rules.starting_cash==2300,"Cancel applied category edits");
    screen.open();check(screen.draft().rules.starting_cash==2600,"Saved category default not restored");
    (void)frame();
    check(click(left+w*0.85F,bottom+10)==retro::NewGameScreen::Result::start,"Start Game button failed");
    const auto actual=screen.create_game();
    check(actual.players().size()==4&&actual.board().profile_id()=="uk-classic"&&actual.rules().starting_cash==2600,"Start Game ignored configuration");
    screen.remember();
    check(retro::load_lineup(dir/"lineup.cfg")==draft.lineup,"Started lineup was not remembered");
    const float preset_button_left=left+100+w*0.36F+4,preset_button_width=(left+w-preset_button_left-8)/3;
    const auto type_text=[&](const char* value) {SDL_Event e{};e.type=SDL_EVENT_TEXT_INPUT;e.text.text=value;(void)frame(&e);};
    (void)click(preset_button_left+5,preset_y+10); // Save preset
    (void)click(left+20,top+82);type_text("Test preset");
    (void)click(left+w*0.80F,top+area_h-23);
    check(std::filesystem::exists(dir/"presets")&&std::distance(std::filesystem::directory_iterator(dir/"presets"),std::filesystem::directory_iterator{})==1,
        "Named preset not saved");
    (void)click(preset_button_left+preset_button_width+10,preset_y+10); // rename
    (void)click(left+20,top+82);(void)frame(&key);type_text("Renamed");
    (void)click(left+w*0.80F,top+area_h-23);
    check(std::distance(std::filesystem::directory_iterator(dir/"presets"),std::filesystem::directory_iterator{})==1,"Rename left duplicate preset");
    for(const auto& item:std::filesystem::directory_iterator(dir/"presets"))
        check(load_rule_configuration(item.path()).name=="Renamed","Preset rename did not persist");
    (void)click(preset_button_left+2*(preset_button_width+4)+5,preset_y+10);
    (void)click(left+w*0.80F,top+area_h-23);
    check(std::filesystem::is_empty(dir/"presets"),"Delete preset did not remove selected item");
    // Select built-in Short Game preset via the list and keep remembered lineup.
    (void)click(left+110,preset_y+10);
    (void)click(left+20,top+33+6*22+10);
    (void)click(left+w*0.80F,bottom+10);
    check(screen.draft().rules.victory_mode==VictoryMode::first_bankruptcy&&screen.draft().rules.starting_deeds_per_player==3&&screen.draft().lineup==draft.lineup,"Preset replaced lineup");
    SetupRules custom_rules;
    custom_rules.chance_deck.edition=CardEdition::custom;
    custom_rules.chance_deck.custom_cards={{1,"Original test reward",CardAction::collect_bank,25,0,std::nullopt,true}};
    const auto imported=dir/"custom.rules";
    save_rule_configuration({"Custom example",custom_rules},imported);
    (void)click(left+w*0.39F,bottom+10);
    (void)click(left+20,top+82);const auto path_text=imported.string();type_text(path_text.c_str());
    (void)click(left+w*0.80F,top+area_h-23);
    check(screen.draft().rules.chance_deck==custom_rules.chance_deck,"Native custom deck import failed");
    open_cards();edition_row(false);
    // Retain the loaded custom deck in the editor when switching to a
    // built-in edition, without storing custom definitions in built-in rules.
    next_edition();accept_cards();
    check(screen.draft().rules.chance_deck.edition==CardEdition::original&&screen.draft().rules.chance_deck.custom_cards.empty(),"Custom to Original did not clear active custom definitions");
    open_cards();edition_row(false);next_edition();previous_edition();previous_edition();accept_cards();
    check(screen.draft().rules.chance_deck==custom_rules.chance_deck,"Loaded custom deck could not be reselected");
    open_cards();edition_row(false);next_edition();next_edition();next_edition();next_edition();accept_cards();
    check(screen.draft().rules.chance_deck==custom_rules.chance_deck,"Loaded custom deck forward cycle lost definitions");
    open_cards();edition_row(true);next_edition();next_edition();next_edition();accept_cards();
    check(screen.draft().rules.community_chest_deck.edition==CardEdition::original,"Chance custom definitions leaked into Community Chest");
    // Replacing the preset with a Chest-only custom deck must also replace
    // the editor's dormant definitions rather than mixing the two presets.
    SetupRules chest_rules;
    chest_rules.community_chest_deck.edition=CardEdition::custom;
    chest_rules.community_chest_deck.custom_cards={{1,"Chest test reward",CardAction::collect_bank,30,0,std::nullopt,true}};
    const auto chest_import=dir/"chest.rules";
    save_rule_configuration({"Chest example",chest_rules},chest_import);
    (void)click(left+w*0.39F,bottom+10);
    (void)click(left+20,top+82);const auto chest_path=chest_import.string();type_text(chest_path.c_str());
    (void)click(left+w*0.80F,top+area_h-23);
    check(screen.draft().rules.community_chest_deck==chest_rules.community_chest_deck,"Chest custom import failed");
    open_cards();edition_row(true);next_edition();next_edition();next_edition();next_edition();accept_cards();
    check(screen.draft().rules.community_chest_deck==chest_rules.community_chest_deck,"Chest custom cycle lost definitions");
    open_cards();edition_row(false);next_edition();next_edition();next_edition();accept_cards();
    check(screen.draft().rules.chance_deck.edition==CardEdition::original,"Prior Chance custom data survived preset replacement");

    for(const auto dimensions:{retro::Canvas{640,480},retro::Canvas{1066,600},retro::Canvas{1600,900}}) {
        ui.begin();ui.clear();(void)screen.draw(ui,dimensions);ui.end();
    }
    // Real shell opens a setup overlay without mutating the existing game.
    shell.restart();shell.resize();const auto bytes=serialize_game(shell.controller.game());
    shell.open_setup();shell.draw();shell.cancel_setup();
    check(shell.modal==Modal::none&&serialize_game(shell.controller.game())==bytes,"Setup cancel changed live game");
    shell.open_setup();shell.draw();
    const auto live=retro::board_layout(shell.canvas);
    const float aw=std::min(static_cast<float>(shell.canvas.width)-18,std::max(620.0F,live.interior.w-8));
    const float ah=std::min(static_cast<float>(shell.canvas.height)-24,std::max(432.0F,live.interior.h-8));
    const float sx=(static_cast<float>(shell.canvas.width)-aw)/2+12,sy=(static_cast<float>(shell.canvas.height)-ah)/2;
    const auto shell_click=[&](float px,float py) {
        SDL_Event e{};e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.button=SDL_BUTTON_LEFT;e.button.x=px;e.button.y=py;
        shell.draw(&e);
    };
    shell_click(sx+70,sy+40); // UK
    shell_click(sx+(aw-24)*0.85F,sy+40); // three seats
    shell_click(sx+(aw-24)*0.85F,sy+ah-22);
    check(shell.modal==Modal::none&&shell.controller.game().board().profile_id()=="uk-classic"&&
        shell.controller.game().players().size()==3,"Shell failed to start selected new game");
}

int run(bool smoke) {
    (void)SDL_SetAppMetadata("Monopoly Retro",nullptr,"io.github.username227.MonopolyRetro");
    (void)SDL_SetHint(SDL_HINT_APP_ID,"io.github.username227.MonopolyRetro");
    require(SDL_Init(SDL_INIT_VIDEO));
    struct Quit {~Quit(){SDL_Quit();}} quit;
    std::filesystem::path path;
    if(!smoke) {
        char* pref=SDL_GetPrefPath("Monopoly","Monopoly");
        if(pref) {std::u8string utf8;for(const char* p=pref;*p;++p) utf8.push_back(static_cast<char8_t>(*p));path=std::filesystem::path(utf8)/"interface.cfg";SDL_free(pref);}
    }
    auto settings=path.empty()?Settings{}:retro::load_settings(path);
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Monopoly",settings.width,settings.height,smoke?SDL_WINDOW_HIDDEN:
            SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY),SDL_DestroyWindow);
    require(window!=nullptr);
    {
        // SDL_SetWindowIcon copies the pixels during this call; no external
        // asset path or SDL_image dependency is needed at runtime.
        auto pixels=retro::app_icon_pixels;
        std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> icon(
            SDL_CreateSurfaceFrom(retro::app_icon_size,retro::app_icon_size,
                SDL_PIXELFORMAT_RGBA32,pixels.data(),retro::app_icon_size*4),SDL_DestroySurface);
        if(smoke) require(icon!=nullptr);
        if(icon) (void)SDL_SetWindowIcon(window.get(),icon.get());
    }
    require(SDL_SetWindowMinimumSize(window.get(),1024,768));
    if(!smoke && settings.positioned) {
        int count=0;
        SDL_DisplayID* displays=SDL_GetDisplays(&count);
        const SDL_Rect desired{settings.x,settings.y,settings.width,settings.height};
        bool visible=false;
        for(int i=0;displays && i<count;++i) {
            SDL_Rect bounds{},overlap{};
            if(SDL_GetDisplayUsableBounds(displays[i],&bounds) && SDL_GetRectIntersection(&bounds,&desired,&overlap) &&
                overlap.w>=100 && overlap.h>=100) {visible=true;break;}
        }
        SDL_free(displays);
        if(visible) (void)SDL_SetWindowPosition(window.get(),settings.x,settings.y);
    }
    // Apply windowed geometry first so restoring from a maximized window
    // returns to the saved normal size and position. Maximize before fullscreen.
    if(!smoke && settings.maximized) {
        if(SDL_MaximizeWindow(window.get())) (void)SDL_SyncWindow(window.get());
        else settings.maximized=false;
    }
    if(!smoke && settings.fullscreen && !SDL_SetWindowFullscreen(window.get(),true)) settings.fullscreen=false;
    std::unique_ptr<SDL_Renderer,decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateRenderer(window.get(),smoke?"software":nullptr),SDL_DestroyRenderer);
    require(renderer!=nullptr);
    if(!smoke) (void)SDL_SetRenderVSync(renderer.get(),1);
    Shell shell(window.get(),renderer.get(),settings,path.empty()?std::filesystem::path{}:path.parent_path());
    shell.resize();if(!smoke) {shell.started=false;shell.dirty=false;if(shell.has_saves()) shell.show(Modal::startup);else shell.open_setup();}shell.tick(0);shell.draw();
    if(smoke) {
        if(shell.actions.empty() || !shell.controller.submit(*decision_context(shell.controller.game()),shell.actions.front()))
            throw std::runtime_error("Smoke test could not dispatch first roll");
        const auto event=shell.controller.take_event();
        if(!event||!event->dice) throw std::runtime_error("Smoke test did not receive dice event");
        for(const auto modal:{Modal::display,Modal::sound,Modal::animation,Modal::pacing,Modal::shortcuts,Modal::help,Modal::about}) {
            shell.show(modal);shell.draw();
        }
        shell.close();shell.command(Command::menu);shell.draw();
        toolkit_smoke(shell);
        center_palette_smoke(shell);
        fullscreen_escape_smoke(shell);
        board_smoke(shell);
        movement_smoke(shell);
        jail_sound_smoke(shell);
        flow_smoke(shell);
        jail_tax_shortcut_smoke(shell);
        cheating_smoke(shell);
        financial_smoke(shell);
        trade_smoke(shell);
        ai_trade_receipt_smoke(shell);
        auction_debt_smoke(shell);
        card_log_smoke(shell);
        setup_smoke(shell);
        victory_smoke(shell);
        fast_mode_smoke(shell);
        live_rules_smoke(shell);
        integration_smoke(shell);
        financial_listing_smoke(shell);
        save_management_smoke(shell);
        statistics_smoke(shell);
        reliability_smoke(shell);
        {
            using namespace retro::update;
            const auto current=parse_version("0.1.0-beta.1"),later=parse_version("v0.1.0-beta.10"),stable=parse_version("0.1.0");
            check(current&&later&&stable&&eligible(*current,*later)&&eligible(*later,*stable)&&
                !eligible(*stable,*later)&&!parse_version("v0.1.0-beta.0"),"Release ordering");
        }
#ifdef _WIN32
        retro::update::test_policy();
#endif
        std::cout<<"SDL3 foundation smoke OK\n";return 0;
    }
#ifdef _WIN32
    if(shell.settings.automatic_updates) shell.start_update_check(false);
#endif
    auto last=SDL_GetTicks();
    while(shell.running) {
        const auto now=SDL_GetTicks();
        shell.tick(now-last);last=now;
        SDL_Event event;
        while(SDL_PollEvent(&event)) {
            if(event.type==SDL_EVENT_QUIT) {shell.request_file(FileAction::quit);if(!shell.running) break;continue;}
            if(event.type==SDL_EVENT_WINDOW_ENTER_FULLSCREEN) shell.settings.fullscreen=true;
            if(event.type==SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) shell.settings.fullscreen=false;
            if(event.type==SDL_EVENT_WINDOW_MOVED||event.type==SDL_EVENT_WINDOW_RESIZED||
                event.type==SDL_EVENT_WINDOW_MAXIMIZED||event.type==SDL_EVENT_WINDOW_RESTORED) shell.window_state();
            // Geometry can change in several events during a transition. Do
            // not render intermediate frames into the changing native target.
            if(event.type==SDL_EVENT_WINDOW_RESIZED||event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED||
                event.type==SDL_EVENT_WINDOW_ENTER_FULLSCREEN||event.type==SDL_EVENT_WINDOW_LEAVE_FULLSCREEN||
                event.type==SDL_EVENT_WINDOW_MAXIMIZED||event.type==SDL_EVENT_WINDOW_RESTORED) {
                shell.resize_if_needed();
                continue;
            }
            try {
            if(event.type==SDL_EVENT_KEY_DOWN && shell.keyboard(event.key)) continue;
            if(event.type==SDL_EVENT_MOUSE_MOTION||event.type==SDL_EVENT_MOUSE_BUTTON_DOWN||event.type==SDL_EVENT_MOUSE_BUTTON_UP||
                event.type==SDL_EVENT_MOUSE_WHEEL) {
                require(SDL_ConvertEventToRenderCoordinates(renderer.get(),&event));
                if(event.type==SDL_EVENT_MOUSE_MOTION) shell.top_hover=event.motion.y>=0&&event.motion.y<30;
            }
            if(event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && shell.open_menu && event.button.y>=30) {
                float left=5;
                for(std::size_t i=0;i<*shell.open_menu;++i) left+=static_cast<float>(menus[i].label.size()*8+24);
                left=std::min(left,static_cast<float>(shell.canvas.width)-304);
                const float bottom=34+static_cast<float>(menus[*shell.open_menu].items.size())*27;
                if(event.button.x<left||event.button.x>=left+300||event.button.y>=bottom) {shell.close();continue;}
            }
            const int old_scale=shell.settings.scale;
            shell.draw(&event,false);
            if(old_scale!=shell.settings.scale) shell.resize();
            } catch(const std::overflow_error& error) {shell.recover_overflow(error);}
        }
        if(shell.running) {
            shell.fast_batch();
            shell.resize_if_needed();
            shell.draw();
        }
#ifdef _WIN32
        if(shell.poll_updates()) last=SDL_GetTicks();
#endif
        SDL_Delay(8);
    }
    shell.window_state();
    if(!path.empty()&&!retro::save_settings(path,shell.settings)) std::cerr<<"Could not save interface preferences\n";
    return 0;
}
} // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc == 1) return run(false);
        if (argc == 2 && std::string_view(argv[1]) == "--smoke-test") return run(true);
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << "Usage: monopoly-gui [--smoke-test | --help]\n";
            return 0;
        }
        std::cerr << "Unknown argument\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "Graphical application: " << e.what() << '\n';
        return 1;
    }
}
