#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cmath>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// The kinds of tags (tags/tags.hpp), declared here so this header needs no JSON before the game's headers.
namespace dc::tags {
enum class Of;
} // namespace dc::tags

/**
 * Hook points (docs/HOOKS.md, after Jeffie's proposal 01): named places where the game makes a decision and lets mods take part.
 * Each hook declares what a handler sees and what it may change; retail's code computes its result as before, then the handlers
 * adjust it, by priority and then the packs' load order, and the engine checks what they leave. With no handler a hook costs one
 * branch. Handlers come from hook_rule documents (a datapack's fixed adjustment) and, once scripting is in, from scripts.
 */
namespace dc::hooks {

enum class Kind {
    Value, /**< A handler adjusts a value the game computed. */
    Event, /**< A happening (Jeffie's proposal 02): before handlers may change or cancel it; after handlers hear what happened, cancelled ones
              what didn't. */
};

/**
 * One of a hook's fields: what a handler sees, or may change.
 */
struct Field {
    std::string name;
    std::string type; /**< "character", "item", "element", "species", "number", "flag"... as --dump-hooks writes it. */
};

/**
 * What a hook is, as --dump-hooks writes it for the API's document and the validator.
 */
struct Declaration {
    std::string        id;
    Kind               kind = Kind::Value;
    std::string        phase = "simulation";
    std::vector<Field> input;  /**< What a handler sees; an event's after and cancelled handlers see it as the before handlers left it. */
    std::vector<Field> output; /**< What a handler may change: a value hook's value, an event's before handlers' changes. */
    bool               cancellable = false;
    std::string        since = "1.0.0";
    std::string        summary;
};

/**
 * A hook_rule document as read (docs/HOOKS.md, "Rules"), its matches and its changes, before a hook compiles it.
 */
struct Rule {
    std::string                                                id;
    std::string                                                source; /**< The file it came from, for reports and the load order. */
    std::string                                                hook;
    int                                                        priority = 0;
    std::vector<std::pair<std::string, std::set<std::string>>> match; /**< An input field and the values it may hold (tags expanded). */
    std::function<bool()>                                      when;  /**< Its condition; empty for always. */

    struct Change {
        std::string                field;
        std::optional<double>      set;
        std::optional<double>      multiply;
        std::optional<double>      add;
        std::optional<std::string> set_id; /**< set's value for a field that takes an ID (an item, or none) rather than a number. */
    };

    std::vector<Change> changes;
};

/**
 * Whether a rule's match value suits a field.
 */
enum class Fit {
    Fits,
    Unknown, /**< An ID nothing loaded has: said, and left out of the match. */
    Wrong,   /**< Not a value the field holds: refuses the rule. */
};

/** A field as a script's handler sees it: its name, and its Luau type (number, string or boolean, or a list's: FieldAccess::rows_type). */
struct ScriptField {
    std::string      name;
    std::string_view type;

    bool operator==(const ScriptField &) const = default;
};

/**
 * One of a hook's fields as a script's handler sees it (script/host.cpp, game.hooks.add): a number, text (a word or an ID), true or false,
 * or a list of rows, and whether the handler may change it. The hook's checks apply to what it leaves, as to a rule's changes. name views
 * the field's own name, a whole std::string's: it ends in a zero byte. A list's rows hold their fields in row_fields' order.
 */
struct ScriptValue {
    std::string_view                      name;
    bool                                  text = false;
    std::string                           word;
    double                                number = 0.0;
    bool                                  output = false;
    bool                                  flag = false; /**< True or false (an event's cancelled), in truth, rather than a number or text. */
    bool                                  truth = false;
    bool                                  list = false; /**< A list of rows (a shop's goods), a list of tables to the script: rows, each row's fields row_fields'. */
    std::vector<std::vector<ScriptValue>> rows;
    const std::vector<ScriptField>       *row_fields = nullptr;
};

/** Whether two lists' rows are the same: each row's fields, as text or numbers. */
inline bool SameRows(const std::vector<std::vector<ScriptValue>> &a, const std::vector<std::vector<ScriptValue>> &b) {
    return std::ranges::equal(a, b, [](const std::vector<ScriptValue> &x, const std::vector<ScriptValue> &y) {
        return std::ranges::equal(x, y, [](const ScriptValue &p, const ScriptValue &q) {
            return p.name == q.name && p.text == q.text && (p.text ? p.word == q.word : p.number == q.number);
        });
    });
}

/**
 * A script's handler as a hook calls it: the fields, which it may change where they're outputs. It deals with its own failures.
 */
using ScriptHandler = std::function<void(std::vector<ScriptValue> &)>;

/**
 * Told when what a script's handler left fails the hook's checks, with why and the field that failed: nothing it left was kept, and the
 * handler's owner switches it off (one handler standing for several, an attached script's decisions, the one that left that field).
 */
using ScriptFailed = std::function<void(const std::string &why, std::string_view field)>;

/**
 * Said when a handler fails: it's switched off for the session and reported, never breaking the game.
 */
void ReportFailure(std::string_view hook, std::string_view owner, std::string_view message);

/**
 * A hook of any kind, as the registry and the rule loader see it.
 */
class Hook {
public:
    explicit Hook(Declaration declaration);
    virtual ~Hook();
    Hook(const Hook &) = delete;
    Hook &operator=(const Hook &) = delete;

    [[nodiscard]] const Declaration &Declared() const { return declaration_; }

    /**
     * Checks a rule against the hook's fields, adding nothing; throws std::runtime_error naming what's wrong.
     */
    virtual void CheckRule(const Rule &rule) const = 0;

    /**
     * Whether hook_rule documents can change anything of it: a value hook with a number or an ID to change; never an event.
     */
    [[nodiscard]] virtual bool TakesRules() const = 0;

    /**
     * Adds a rule CheckRule passed as a handler.
     */
    virtual void AddRule(const Rule &rule) = 0;

    /**
     * Takes away the handlers rules gave (the packs are read again), keeping the others.
     */
    virtual void ClearRules() = 0;

    /**
     * How a rule's match names its tags: the kind of tag a text field's values are, or none.
     */
    [[nodiscard]] virtual std::optional<tags::Of> TagsOf(std::string_view field) const = 0;

    /**
     * Whether a match value suits a field (after tags are expanded).
     */
    [[nodiscard]] virtual Fit CheckValue(std::string_view field, const std::string &value) const = 0;

    /**
     * Whether a field is an ID-like number (FieldAccess::whole_number): a rule gives it as whole numbers, in its match and its set,
     * rather than words, IDs or tags.
     */
    [[nodiscard]] virtual bool TakesWholeNumbers(std::string_view field) const = 0;

    /**
     * Whether scripts' handlers can take part: a value hook whose every field a script sees (a number, text, true or false, or a list a
     * handler may change), or an event a before handler takes part in.
     */
    [[nodiscard]] virtual bool TakesScripts() const { return false; }

    /**
     * Adds a script's handler, run by priority with the others: sees every field, and what it leaves of the outputs is set as a rule's
     * change is, checked the same way, all of it or, where any fails (an ID that doesn't fit, a number that isn't one), none, failed told
     * why. For a hook that TakesScripts; throws std::logic_error for another.
     */
    virtual void AddScript(ScriptHandler /*handler*/, ScriptFailed /*failed*/, int /*priority*/, std::string /*owner*/) {
        throw std::logic_error(Declared().id + " takes no scripts' handlers");
    }

    /** Takes away every handler an owner added. */
    virtual void RemoveOwner(std::string_view owner) = 0;

    /**
     * The fields a script's handler sees, in order, each with its Luau type, cancelled last where the handler sees it: what
     * --dump-hooks writes as a hook's script fields (the declarations modders check against are generated from it), and what a test holds
     * to the declaration. Empty for a hook that takes no scripts.
     */
    [[nodiscard]] virtual std::vector<ScriptField> ScriptFields() const { return {}; }

private:
    Declaration declaration_;
};

/**
 * Every hook declared, in the order declared.
 */
const std::vector<Hook *> &All();

/**
 * A hook by its ID, or null.
 */
Hook *Find(std::string_view id);

/**
 * Writes every hook's declaration to file as JSON (kind hook_points). False when it can't be written.
 */
bool Dump(const std::filesystem::path &file);

/**
 * Reads every pack's hook_rule documents (gameplay/hooks/) onto the hooks, after taking away the rules read before (other
 * handlers stay). Rules of one priority run in the packs' load order. After the items, tags, species and shops they name.
 */
void LoadRules();

/**
 * How a rule reads a field of a hook's context: as text for matching, as a number for a change.
 */
template <class Context>
struct FieldAccess {
    Field                                               field;
    std::optional<tags::Of>                             tags;   /**< Values matched may be tags of this kind. */
    std::function<std::string(const Context &)>         text;   /**< For matching; empty when the field isn't matched on. */
    std::function<Fit(const std::string &)>             fits;   /**< Whether a match value suits the field; empty for any. */
    std::function<double(const Context &)>              number; /**< For a change; empty when the field can't be changed. */
    std::function<void(Context &, double)>              set;
    std::function<void(Context &, const std::string &)> set_id; /**< For a field set to an ID (fits says which suit); empty otherwise. */
    /** An ID-like number (a villager, a message): a rule's match gives whole numbers, compared with text (the number written out), and
        a rule only sets it, to a whole number fits takes. */
    bool whole_number = false;
    /** What a script's handler sees of a field rules don't match on: as text, or as true or false. Empty for the rest. */
    std::function<std::string(const Context &)> seen;
    std::function<bool(const Context &)>        flag;
    /** A list a script's handler sees as a list of tables and may change (a shop's goods), which rules don't: each row's fields (number
        or string, in order), the list's Luau type ({{item: string, price: number}}), the rows as a handler sees them, what's wrong with
        rows a handler left (or nothing), and setting them. */
    std::vector<ScriptField>                                                                 rows_fields;
    std::string                                                                              rows_type;
    std::function<std::vector<std::vector<ScriptValue>>(const Context &)>                    rows;
    std::function<std::optional<std::string>(const std::vector<std::vector<ScriptValue>> &)> wrong_rows;
    std::function<void(Context &, const std::vector<std::vector<ScriptValue>> &)>            set_rows;
};

/**
 * A text field's fits for a fixed list of words: one of them fits, anything else is wrong.
 */
inline std::function<Fit(const std::string &)> OneOf(std::vector<std::string_view> words) {
    return [words = std::move(words)](const std::string &value) { return std::ranges::contains(words, value) ? Fit::Fits : Fit::Wrong; };
}

/**
 * A field read as a number from a context's member, for handlers to see; one a rule changes adds its set.
 */
template <class Context, class Number>
FieldAccess<Context> NumberField(std::string name, Number Context::*member) {
    FieldAccess<Context> access{
        .field = {.name = std::move(name), .type = "number"}
    };
    access.number = [member](const Context &context) { return static_cast<double>(context.*member); };
    return access;
}

/**
 * An ID-like number read from a context's member (a villager, a message; FieldAccess::whole_number): a rule matches it by whole numbers
 * from least to most. One a hook lets a rule change adds its set. Its type is its own, never "number", which rules don't match: the
 * schemas' HOOK_MATCH (tools/datapacks/build_schemas.py) says how a rule writes each type. Throws std::logic_error for "number".
 */
template <class Context>
FieldAccess<Context> WholeNumberField(std::string name, std::string type, int Context::*member, int least, int most) {
    if (type == "number") {
        throw std::logic_error(name + ": a whole-number field needs a type of its own, which the schemas' HOOK_MATCH names");
    }
    FieldAccess<Context> access{
        .field = {.name = std::move(name), .type = std::move(type)},
        .whole_number = true
    };
    access.text = [member](const Context &context) { return std::to_string(context.*member); };
    access.fits = [least, most](const std::string &value) {
        long long   number = 0;
        const char *end = value.data() + value.size();
        const auto [at, error] = std::from_chars(value.data(), end, number);
        return error == std::errc() && at == end && number >= least && number <= most ? Fit::Fits : Fit::Wrong;
    };
    access.number = [member](const Context &context) { return static_cast<double>(context.*member); };
    return access;
}

/**
 * Whether a script's handler can see every field: each a number, text (an ID it may set is read as text), true or false, or a list.
 */
template <class Context>
bool ScriptsSeeAll(const std::vector<FieldAccess<Context>> &fields) {
    return !fields.empty() && std::ranges::all_of(fields, [](const FieldAccess<Context> &access) {
        return access.set_id ? static_cast<bool>(access.text) : access.text || access.number || access.seen || access.flag || access.rows;
    });
}

/** How a script's handler sees a field: a list as its rows_type, a number where it's read as one (not an ID it may set), text where it's
 * read as text, else true or false. RunScript gives it so, and ScriptFields declares it so. */
template <class Context>
std::string_view ScriptType(const FieldAccess<Context> &access) {
    if (access.rows) {
        return access.rows_type;
    }
    return access.number && !access.set_id ? "number" : access.text || access.seen ? "string"
                                                                                   : "boolean";
}

/** Whether a script's handler may change a list a hook's fields hold (FieldAccess::set_rows): it takes scripts, though no rules. */
template <class Context>
bool ScriptsChangeAList(const std::vector<FieldAccess<Context>> &fields) {
    return std::ranges::any_of(fields, [](const FieldAccess<Context> &access) { return static_cast<bool>(access.set_rows); });
}

/** The fields a script's handler sees as RunScript gives them (ScriptType), cancelled after them where the handler may cancel. */
template <class Context>
std::vector<ScriptField> ScriptFieldsOf(const std::vector<FieldAccess<Context>> &fields, bool cancellable = false) {
    std::vector<ScriptField> seen;
    for (const FieldAccess<Context> &access : fields) {
        seen.push_back({.name = access.field.name, .type = ScriptType(access)});
    }
    if (cancellable && requires(Context &each) { each.cancelled = true; }) {
        seen.push_back({.name = "cancelled", .type = "boolean"});
    }
    return seen;
}

/**
 * What's wrong with an output a script's handler left, by the checks a rule's change has, or nothing.
 */
template <class Context>
std::optional<std::string> WrongScriptValue(const FieldAccess<Context> &access, const ScriptValue &value) {
    if (access.set_id) {
        const Fit fit = access.fits ? access.fits(value.word) : Fit::Fits;
        if (fit == Fit::Unknown) {
            return std::format("nothing loaded is {}, so {} can't be set to it", value.word, access.field.name);
        }
        return fit == Fit::Wrong ? std::optional(std::format("{} is not a value {} holds", value.word, access.field.name)) : std::nullopt;
    }
    if (!std::isfinite(value.number)) {
        return access.field.name + " was left a number that isn't one";
    }
    constexpr double kMostWhole = 1e15;
    if (access.whole_number && (std::trunc(value.number) != value.number || std::abs(value.number) > kMostWhole ||
                                (access.fits && access.fits(std::to_string(static_cast<long long>(value.number))) != Fit::Fits))) {
        return std::format("{} is not a value {} holds", value.number, access.field.name);
    }
    return std::nullopt;
}

/**
 * Text as a script sees it: none where there's none (an empty ID or word), as the events' payloads write it.
 */
inline std::string ScriptText(std::string text) {
    return text.empty() ? std::string("none") : text;
}

/**
 * A script's handler on a context: every field as it sees it (an ID's or a word's text, else the number), and an event's cancelled where
 * it has one; then the outputs it changed, each checked as a rule's change is, set only if all pass (else failed told why).
 */
template <class Context>
void RunScript(const std::vector<FieldAccess<Context>> &fields, const ScriptHandler &handler, const ScriptFailed &failed, Context &context,
               bool cancellable = false) {
    constexpr bool has_cancel = requires(Context &each) { each.cancelled = true; };
    cancellable = cancellable && has_cancel;
    std::vector<ScriptValue> values;
    values.reserve(fields.size() + 1);
    for (const FieldAccess<Context> &access : fields) {
        ScriptValue            value{.name = access.field.name, .output = access.set || access.set_id};
        const std::string_view type = ScriptType(access);
        if (access.rows) {
            value.list = true;
            value.rows = access.rows(context);
            value.row_fields = &access.rows_fields;
            value.output = static_cast<bool>(access.set_rows);
        } else if (type == "number") {
            value.number = access.number(context);
        } else if (type == "string") {
            value.text = true;
            value.word = ScriptText(access.text ? access.text(context) : access.seen(context));
        } else {
            value.flag = true;
            value.truth = access.flag(context);
        }
        values.push_back(std::move(value));
    }
    if constexpr (has_cancel) {
        if (cancellable) {
            values.push_back({.name = "cancelled", .output = true, .flag = true, .truth = context.cancelled});
        }
    }
    handler(values);
    std::vector<std::size_t> changed;
    for (std::size_t i = 0; i < fields.size(); i++) {
        const FieldAccess<Context> &access = fields[i];
        const ScriptValue          &value = values[i];
        if (access.rows) {
            if (!value.output || SameRows(value.rows, access.rows(context))) {
                continue;
            }
            if (std::optional<std::string> wrong = access.wrong_rows(value.rows)) {
                failed(*wrong, access.field.name);
                return;
            }
            changed.push_back(i);
            continue;
        }
        if (!value.output || (value.text ? value.word == ScriptText(access.text(context)) : value.number == access.number(context))) {
            continue;
        }
        if (std::optional<std::string> wrong = WrongScriptValue(access, value)) {
            failed(*wrong, access.field.name);
            return;
        }
        changed.push_back(i);
    }
    for (const std::size_t i : changed) {
        if (fields[i].rows) {
            fields[i].set_rows(context, values[i].rows);
        } else if (fields[i].set_id) {
            fields[i].set_id(context, values[i].word);
        } else {
            fields[i].set(context, values[i].number);
        }
    }
    if constexpr (has_cancel) {
        if (cancellable) {
            context.cancelled = values.back().truth;
        }
    }
}

/**
 * A hook's handlers of one kind, taking Arg (a context, or a const one), in the order they run: by priority (higher first), then
 * in the order added.
 */
template <class Arg>
class Handlers {
public:
    using Handler = std::function<void(Arg)>;

    [[nodiscard]] bool Active() const { return !entries_.empty(); }

    /**
     * Changes whenever the handlers do (one added, or any taken away), for what's worked out from their answers and kept: every add
     * counts up, and a removal shortens the list.
     */
    [[nodiscard]] std::uint64_t Signature() const { return (static_cast<std::uint64_t>(next_) << 32) | entries_.size(); }

    /**
     * Adds a handler. Added from inside a run, it takes effect once the run ends. rule: given by a hook_rule document.
     */
    void Add(Handler handler, int priority, std::string owner, bool rule = false) {
        if (running_) {
            pending_.push_back({.priority = priority, .owner = std::move(owner), .handler = std::move(handler), .rule = rule});
            return;
        }
        entries_.push_back({.priority = priority, .order = next_++, .owner = std::move(owner), .handler = std::move(handler), .rule = rule});
        std::ranges::stable_sort(entries_, [](const Entry &a, const Entry &b) { return a.priority != b.priority ? a.priority > b.priority : a.order < b.order; });
    }

    /**
     * Runs the handlers in order. One that throws is taken away and reported under hook. A run from inside a run reaches no
     * handler: the outer run's are already busy.
     */
    void Run(std::string_view hook, Arg context) {
        if (running_) {
            return;
        }
        std::vector<std::size_t> failed;
        {
            // Whatever leaves the loop, the handlers aren't left running.
            struct Running {
                bool &flag;

                explicit Running(bool &running) : flag(running) { flag = true; }

                ~Running() { flag = false; }

                Running(const Running &) = delete;
                Running &operator=(const Running &) = delete;
            } running(running_);

            for (std::size_t i = 0; i < entries_.size(); i++) {
                try {
                    entries_[i].handler(context);
                } catch (const std::exception &error) {
                    failed.push_back(i);
                    ReportFailure(hook, entries_[i].owner, error.what());
                } catch (...) {
                    failed.push_back(i);
                    ReportFailure(hook, entries_[i].owner, "it threw something that isn't an error");
                }
            }
        }
        for (auto index = failed.rbegin(); index != failed.rend(); ++index) {
            entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(*index));
        }
        // What was taken away during the run goes from the handlers that were in place; one added after it, waiting in pending_, stays.
        if (clear_pending_) {
            clear_pending_ = false;
            const bool rules_only = std::exchange(clear_rules_only_, true);
            std::erase_if(entries_, [rules_only](const Entry &entry) { return !rules_only || entry.rule; });
        }
        for (const std::string &owner : owners_pending_) {
            std::erase_if(entries_, [&owner](const Entry &entry) { return entry.owner == owner; });
        }
        owners_pending_.clear();
        for (Entry &entry : pending_) {
            Add(std::move(entry.handler), entry.priority, std::move(entry.owner), entry.rule);
        }
        pending_.clear();
    }

    /**
     * Takes away every handler an owner added (the script host's bridge as no script listens any more). From inside a run, once the run
     * ends; one added during the run and still waiting goes at once.
     */
    void RemoveOwner(std::string_view owner) {
        std::erase_if(pending_, [owner](const Entry &entry) { return entry.owner == owner; });
        if (running_) {
            owners_pending_.emplace_back(owner);
            return;
        }
        std::erase_if(entries_, [owner](const Entry &entry) { return entry.owner == owner; });
    }

    /**
     * Takes away every handler, or only those rules gave. From inside a run, once the run ends.
     */
    void Remove(bool rules_only) {
        // One added during the run and still waiting goes at once; those in place, once the run ends.
        std::erase_if(pending_, [rules_only](const Entry &entry) { return !rules_only || entry.rule; });
        if (running_) {
            clear_pending_ = true;
            clear_rules_only_ = clear_rules_only_ && rules_only;
            return;
        }
        std::erase_if(entries_, [rules_only](const Entry &entry) { return !rules_only || entry.rule; });
        std::erase_if(pending_, [rules_only](const Entry &entry) { return !rules_only || entry.rule; });
        clear_rules_only_ = true;
    }

private:
    struct Entry {
        int         priority = 0;
        int         order = 0;
        std::string owner;
        Handler     handler;
        bool        rule = false;
    };

    std::vector<Entry>       entries_;
    std::vector<Entry>       pending_;        /**< Added while a run was in progress. */
    std::vector<std::string> owners_pending_; /**< Owners whose handlers go once the run in progress ends. */
    int                      next_ = 0;
    bool                     running_ = false;
    bool                     clear_pending_ = false;
    bool                     clear_rules_only_ = true;
};

/**
 * A hook whose handlers see and change a Context.
 */
template <class Context>
class Point final : public Hook {
public:
    using Handler = std::function<void(Context &)>;

    Point(Declaration declaration, std::vector<FieldAccess<Context>> fields) : Hook(std::move(declaration)), fields_(std::move(fields)) {
        // A list a script sees has its rows' fields and Luau type; one it may change, the checks its rows pass.
        for (const FieldAccess<Context> &access : fields_) {
            if ((access.rows && (access.rows_fields.empty() || access.rows_type.empty())) || (access.set_rows && (!access.rows || !access.wrong_rows))) {
                throw std::logic_error(std::format("{}: the list {} lacks its rows' fields, its type or its checks", Declared().id, access.field.name));
            }
        }
    }

    /**
     * Whether any handler would run: the one branch retail's code pays when none does.
     */
    [[nodiscard]] bool Active() const { return handlers_.Active(); }

    /** Changes whenever the handlers do (Handlers::Signature). */
    [[nodiscard]] std::uint64_t Signature() const { return handlers_.Signature(); }

    /**
     * Adds a handler; they run by priority (higher first), then in the order added. Added from inside a handler, it takes effect
     * once the run in progress ends.
     */
    void Add(Handler handler, int priority, std::string owner) { handlers_.Add(std::move(handler), priority, std::move(owner)); }

    /**
     * Runs the handlers in order, each seeing what the one before it left. One that throws is taken away and reported. A handler
     * that runs this hook again reaches no handler: the outer run's are already busy.
     */
    void Run(Context &context) { handlers_.Run(Declared().id, context); }

    /**
     * Takes away every handler.
     */
    void Clear() { handlers_.Remove(false); }

    void RemoveOwner(std::string_view owner) override { handlers_.RemoveOwner(owner); }

    void ClearRules() override { handlers_.Remove(true); }

    [[nodiscard]] bool TakesScripts() const override {
        return (TakesRules() || ScriptsChangeAList(fields_)) && ScriptsSeeAll(fields_);
    }

    [[nodiscard]] std::vector<ScriptField> ScriptFields() const override {
        return TakesScripts() ? ScriptFieldsOf(fields_) : std::vector<ScriptField>{};
    }

    void AddScript(ScriptHandler handler, ScriptFailed failed, int priority, std::string owner) override {
        if (!TakesScripts()) {
            Hook::AddScript(std::move(handler), std::move(failed), priority, std::move(owner));
        }
        handlers_.Add([this, handler = std::move(handler), failed = std::move(failed)](Context &context) { RunScript(fields_, handler, failed, context); },
                      priority, std::move(owner));
    }

    [[nodiscard]] std::optional<tags::Of> TagsOf(std::string_view field) const override {
        const FieldAccess<Context> *access = Access(field);
        return access != nullptr ? access->tags : std::nullopt;
    }

    [[nodiscard]] Fit CheckValue(std::string_view field, const std::string &value) const override {
        const FieldAccess<Context> *access = Access(field);
        return access == nullptr || !access->fits ? Fit::Fits : access->fits(value);
    }

    [[nodiscard]] bool TakesWholeNumbers(std::string_view field) const override {
        const FieldAccess<Context> *access = Access(field);
        return access != nullptr && access->whole_number;
    }

    void CheckRule(const Rule &rule) const override { (void) Compile(rule); }

    [[nodiscard]] bool TakesRules() const override {
        return std::ranges::any_of(fields_, [](const FieldAccess<Context> &access) { return access.set || access.set_id; });
    }

    void AddRule(const Rule &rule) override { handlers_.Add(Compile(rule), rule.priority, rule.source, true); }

private:
    const FieldAccess<Context> *Access(std::string_view name) const {
        const auto found = std::ranges::find(fields_, name, [](const FieldAccess<Context> &access) { return access.field.name; });
        return found != fields_.end() ? &*found : nullptr;
    }

    // A rule as a handler: its matches, its condition, then its changes. Throws for a rule the hook can't use.
    Handler Compile(const Rule &rule) const {
        struct Match {
            const FieldAccess<Context> *access;
            std::set<std::string>       values;
        };

        struct Change {
            const FieldAccess<Context> *access;
            Rule::Change                change;
        };

        // A hook none of whose fields is a number or an ID a rule could change (a list) takes no rules at all.
        if (!TakesRules()) {
            throw std::runtime_error(Declared().id + " takes no rules: what it changes is neither a number nor an ID");
        }
        std::vector<Match>  matches;
        std::vector<Change> changes;
        for (const auto &[name, values] : rule.match) {
            const FieldAccess<Context> *access = Access(name);
            if (access == nullptr || !access->text) {
                throw std::runtime_error(name + " is not something " + Declared().id + " can match on");
            }
            matches.push_back({access, values});
        }
        for (const Rule::Change &change : rule.changes) {
            const FieldAccess<Context> *access = Access(change.field);
            if (access == nullptr || (!access->set && !access->set_id)) {
                throw std::runtime_error(change.field + " is not something " + Declared().id + " lets a rule change");
            }
            if (access->set_id) {
                // A field of IDs is only set, to an ID that suits it and is loaded.
                if (!change.set_id || change.multiply || change.add) {
                    throw std::runtime_error(change.field + " takes an ID to set, not a number");
                }
                if (const Fit fit = access->fits ? access->fits(*change.set_id) : Fit::Fits; fit == Fit::Wrong) {
                    throw std::runtime_error(*change.set_id + " is not a value " + change.field + " holds");
                } else if (fit == Fit::Unknown) {
                    throw std::runtime_error("nothing loaded is " + *change.set_id + ", so the rule can't set " + change.field + " to it");
                }
            } else if (change.set_id) {
                throw std::runtime_error(change.field + " takes a number, not " + *change.set_id);
            } else if (access->whole_number) {
                // An ID-like number is only set, to a whole number the field holds: scaled or added to, it would name something else.
                if (!change.set || change.multiply || change.add) {
                    throw std::runtime_error(change.field + " takes a whole number to set, not to multiply or add to");
                }
                constexpr double kMostWhole = 1e15; // well within a long long, so the number is written out safely
                const double     number = *change.set;
                if (std::trunc(number) != number || std::abs(number) > kMostWhole ||
                    (access->fits && access->fits(std::to_string(static_cast<long long>(number))) != Fit::Fits)) {
                    throw std::runtime_error(std::format("{} is not a value {} holds", number, change.field));
                }
            }
            changes.push_back({access, change});
        }
        if (changes.empty()) {
            throw std::runtime_error("a rule changes nothing");
        }
        return [matches = std::move(matches), changes = std::move(changes), when = rule.when](Context &context) {
            for (const Match &match : matches) {
                if (!match.values.contains(match.access->text(context))) {
                    return;
                }
            }
            if (when && !when()) {
                return;
            }
            // Set, then multiply, then add, each change on what the one before left.
            for (const Change &change : changes) {
                if (change.change.set_id) {
                    change.access->set_id(context, *change.change.set_id);
                    continue;
                }
                double value = change.access->number(context);
                value = change.change.set.value_or(value);
                value *= change.change.multiply.value_or(1.0);
                value += change.change.add.value_or(0.0);
                if (!std::isfinite(value)) {
                    throw std::runtime_error(change.change.field + " came to a number that isn't one");
                }
                change.access->set(context, value);
            }
        };
    }

    std::vector<FieldAccess<Context>> fields_;
    Handlers<Context &>               handlers_;
};

/**
 * A happening's hook (Kind::Event): before handlers see a Context and may change what the declaration's output names or cancel it
 * (Context's cancelled; a later handler may undo an earlier's cancel, the last word winning); then the game checks what they left
 * and either goes ahead, after which after handlers hear it with the final values, or doesn't, and cancelled handlers hear it.
 * hook_rule documents adjust only value hooks: an event takes handlers from code (and, once scripting is in, scripts).
 */
template <class Context>
class Event final : public Hook {
public:
    using Before = std::function<void(Context &)>;
    using Notice = std::function<void(const Context &)>;

    /**
     * fields: what a script's before handler sees and may change (the declaration's input, its output's with a set), as a value hook's
     * are; none, and scripts take no part before it happens (they hear it after, as an event).
     */
    explicit Event(Declaration declaration, std::vector<FieldAccess<Context>> fields = {}) : Hook(std::move(declaration)), fields_(std::move(fields)) {}

    /**
     * Whether any handler would run, of any half: the one branch retail's code pays when none does.
     */
    [[nodiscard]] bool Active() const { return before_.Active() || after_.Active() || cancelled_.Active(); }

    /**
     * Adds a before handler. A notice (an event with nothing to change and no cancel) takes none: throws std::logic_error.
     */
    void AddBefore(Before handler, int priority, std::string owner) {
        if (IsNotice()) {
            throw std::logic_error(Declared().id + " is a notice: it takes only after handlers");
        }
        before_.Add(std::move(handler), priority, std::move(owner));
    }

    void AddAfter(Notice handler, int priority, std::string owner) { after_.Add(std::move(handler), priority, std::move(owner)); }

    /**
     * Adds a cancelled handler; an event that can't be cancelled takes none: throws std::logic_error.
     */
    void AddCancelled(Notice handler, int priority, std::string owner) {
        if (!Declared().cancellable) {
            throw std::logic_error(Declared().id + " can't be cancelled: it takes no cancelled handlers");
        }
        cancelled_.Add(std::move(handler), priority, std::move(owner));
    }

    /**
     * An event with nothing a before handler may change and no cancel: the game tells only its after handlers.
     */
    [[nodiscard]] bool IsNotice() const { return Declared().output.empty() && !Declared().cancellable; }

    /**
     * Runs the before handlers, each seeing what the one before it left. The game then checks the context and calls After or
     * Cancelled.
     */
    void RunBefore(Context &context) { before_.Run(Declared().id, context); }

    void RunAfter(const Context &context) { after_.Run(Declared().id, context); }

    void RunCancelled(const Context &context) { cancelled_.Run(Declared().id, context); }

    /**
     * Takes away every handler.
     */
    void Clear() {
        before_.Remove(false);
        after_.Remove(false);
        cancelled_.Remove(false);
    }

    /** Takes away every handler an owner added, of any half. */
    void RemoveOwner(std::string_view owner) override {
        before_.RemoveOwner(owner);
        after_.RemoveOwner(owner);
        cancelled_.RemoveOwner(owner);
    }

    void CheckRule(const Rule & /*rule*/) const override {
        throw std::runtime_error(Declared().id + " is an event, and rules adjust only value hooks");
    }

    void AddRule(const Rule &rule) override { CheckRule(rule); }

    [[nodiscard]] bool TakesRules() const override { return false; }

    void ClearRules() override {}

    [[nodiscard]] std::optional<tags::Of> TagsOf(std::string_view /*field*/) const override { return std::nullopt; }

    [[nodiscard]] Fit CheckValue(std::string_view /*field*/, const std::string & /*value*/) const override { return Fit::Fits; }

    [[nodiscard]] bool TakesWholeNumbers(std::string_view /*field*/) const override { return false; }

    [[nodiscard]] bool TakesScripts() const override { return !IsNotice() && ScriptsSeeAll(fields_); }

    [[nodiscard]] std::vector<ScriptField> ScriptFields() const override {
        return TakesScripts() ? ScriptFieldsOf(fields_, Declared().cancellable) : std::vector<ScriptField>{};
    }

    /**
     * A script's handler is a before handler: it sees the fields and cancelled (a cancellable event's), and what it leaves of the outputs
     * and the cancel is kept, checked as a value hook's are, before the game's own checks of what the before handlers left.
     */
    void AddScript(ScriptHandler handler, ScriptFailed failed, int priority, std::string owner) override {
        if (!TakesScripts()) {
            Hook::AddScript(std::move(handler), std::move(failed), priority, std::move(owner));
        }
        before_.Add([this, handler = std::move(handler), failed = std::move(failed)](Context &context) {
            RunScript(fields_, handler, failed, context, Declared().cancellable);
        },
                    priority, std::move(owner));
    }

private:
    std::vector<FieldAccess<Context>> fields_;
    Handlers<Context &>               before_;
    Handlers<const Context &>         after_;
    Handlers<const Context &>         cancelled_;
};

} // namespace dc::hooks
