// The offline sentence translator as a library for the phone app: Mozilla's Bergamot (the engine Firefox translates
// with) behind four C functions. Android lets an app load libraries but not start programs of its own, so the phone
// loads this one (OfflineTranslator) where the desktop starts the separate program.
//
// The model stays loaded between calls: about a quarter of a second saved each time, about 100 MB of memory while it is.
// One call at a time per translator (the app asks from one thread).
#include "translator/parser.h"
#include "translator/response.h"
#include "translator/response_options.h"
#include "translator/service.h"

#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#define EXPORTED extern "C" __attribute__((visibility("default")))

namespace {

struct Translator {
    // One thread: a sentence can't be split over more.
    marian::bergamot::BlockingService service{marian::bergamot::BlockingService::Config{}};
    std::shared_ptr<marian::bergamot::TranslationModel> model;
};

void say(char* out, int size, const char* text)
{
    if (!out || size <= 0) return;
    std::strncpy(out, text, static_cast<size_t>(size) - 1);
    out[size - 1] = '\0';
}

}  // namespace

// Loads the model a settings file names (OfflineTranslator::configFor). Null when it can't; `error` then says why.
EXPORTED void* biblioglot_translator_open(const char* configPath, char* error, int errorSize)
{
    marian::setThrowExceptionOnAbort(true);   // a damaged model is an error here, never the end of the app
    try {
        auto t = std::make_unique<Translator>();
        auto options = marian::bergamot::parseOptionsFromFilePath(configPath);
        t->model = std::make_shared<marian::bergamot::TranslationModel>(options, /*replicas=*/1);
        return t.release();
    } catch (const std::exception& e) {
        say(error, errorSize, e.what());
    } catch (...) {
        say(error, errorSize, "unknown error");
    }
    return nullptr;
}

// The text (UTF-8) translated, its paragraphs kept apart by their blank lines. Null when it can't. Given back with
// biblioglot_translator_free.
EXPORTED char* biblioglot_translator_translate(void* translator, const char* text, char* error, int errorSize)
{
    auto* t = static_cast<Translator*>(translator);
    if (!t || !text) return nullptr;
    try {
        std::vector<std::string> source{std::string(text)};
        const std::vector<marian::bergamot::ResponseOptions> options(1);
        const std::vector<marian::bergamot::Response> answers = t->service.translateMultiple(t->model, std::move(source), options);
        if (answers.empty()) return nullptr;
        const std::string& out = answers.front().target.text;
        auto* copy = static_cast<char*>(std::malloc(out.size() + 1));
        if (copy) std::memcpy(copy, out.c_str(), out.size() + 1);
        return copy;
    } catch (const std::exception& e) {
        say(error, errorSize, e.what());
    } catch (...) {
        say(error, errorSize, "unknown error");
    }
    return nullptr;
}

EXPORTED void biblioglot_translator_free(char* text) { std::free(text); }

EXPORTED void biblioglot_translator_close(void* translator) { delete static_cast<Translator*>(translator); }
