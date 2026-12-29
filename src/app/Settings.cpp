#include "Settings.h"

#include "core/services/DashboardChart.h"
#include "core/translate/LanguagePacks.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {

// One table drives load and save, so the two never disagree. Unknown keys in the file are ignored and missing
// keys keep their defaults, so old or newer settings files never stop the app from starting.
template <typename F>
void fields(Settings& s, F&& f)
{
    f("geometry", s.geometry);
    f("show_contents", s.showContents);
    f("show_notebook", s.showNotebook);
    f("show_bilingual", s.showBilingual);
    f("show_practice", s.showPractice);
    f("practice_width", s.practiceWidth);
    f("practice_on_left", s.practiceOnLeft);
    f("contents_width", s.contentsWidth);
    f("search_width", s.searchWidth);
    f("notebook_width", s.notebookWidth);
    f("bilingual_width", s.bilingualWidth);
    f("translation_popup_width", s.translationPopupWidth);
    f("translation_popup_height", s.translationPopupHeight);
    f("dictionary_card_width", s.dictionaryCardWidth);
    f("dictionary_card_height", s.dictionaryCardHeight);
    f("note_popup_width", s.notePopupWidth);
    f("note_popup_height", s.notePopupHeight);
    f("meaning_groups_folded", s.meaningGroupsFolded);
    f("text_size_pct", s.look.textSizePct);
    f("line_spacing_pct", s.look.lineSpacingPct);
    f("margin_px", s.look.marginPx);
    f("page_width_em", s.look.pageWidthEm);
    f("columns", s.look.columns);
    f("justify", s.look.justify);
    f("hyphenate", s.look.hyphenate);
    f("font", s.look.font);
    f("theme", s.theme);
    f("recent_themes", s.recentThemes);
    f("reading_speed", s.readingSpeed);
    f("footer_shows_pages", s.footerPagesLeft);
    f("highlight_order", s.highlightOrder);
    f("library_list", s.libraryList);
    f("stats_order", s.statsOrder);
    f("stats_hidden", s.statsHidden);
    f("stats_styles", s.statsStyles);
    f("stats_wide", s.statsWide);
    f("stats_charts", s.statsCharts);
    f("stats_range_days", s.statsRangeDays);
    f("stats_locked", s.statsLocked);
    f("stats_look", s.statsLook);
    f("library_sort", s.librarySort);
    f("library_sort_reversed", s.librarySortReversed);
    f("library_custom_order", s.libraryCustomOrder);
    f("library_zoom_pct", s.libraryZoomPct);
    f("library_show", s.libraryShow);
    f("library_own_section", s.libraryOwnSection);
    f("page_turn", s.pageTurn);
    f("page_turn_ms", s.pageTurnMs);
    f("page_turn_motion", s.pageTurnMotion);
    f("page_turn_arrows", s.pageTurnArrows);
    f("translate_on_select", s.translateOnSelect);
    f("ask_bookmark_on_close", s.askBookmarkOnClose);
    f("lock_page_while_practicing", s.lockPageWhilePracticing);
    f("offline_books", s.offlineBooks);
    f("page_directions", s.pageDirections);
    f("use_gemini", s.useGemini);
    f("gemini_model", s.geminiModel);
    f("gemini_explain_only", s.geminiExplainOnly);
    f("use_lm_studio", s.useLmStudio);
    f("lm_studio_address", s.lmStudioAddress);
    f("lm_studio_model", s.lmStudioModel);
    f("sync_auto", s.syncAuto);
    f("sync_device_name", s.syncDeviceName);
    f("sync_account_name", s.syncAccountName);
    f("sync_account_email", s.syncAccountEmail);
    f("sync_upload_books", s.syncUploadBooks);
    f("sync_download_all", s.syncDownloadAll);
    f("sync_mobile_data", s.syncMobileData);
    f("use_dictionary", s.useDictionary);
    f("use_offline_translator", s.useOfflineTranslator);
    f("reader_language", s.readerLanguage);
    f("practice_languages", s.practiceLanguages);
    f("welcome_shown", s.welcomeShown);
    f("speech_rate_pct", s.speechRatePct);
    f("speech_volume_pct", s.speechVolumePct);
    f("read_words_aloud", s.readWordsAloud);
    f("speech_voices", s.speechVoices);
    f("tap_selects_word", s.tapSelectsWord);
    f("lookup_sheet_pct", s.lookupSheetPct);
    f("card_sheet_pct", s.cardSheetPct);
    f("look_sheet_pct", s.lookSheetPct);
    f("narrow_margins", s.narrowMargins);
    f("practice_dock_pct", s.practiceDockPct);
    f("practice_dock_full", s.practiceDockFull);
    f("practice_translate_engine", s.practiceTranslateEngine);
    f("bars_upright", s.barsUpright);
    f("bars_sideways", s.barsSideways);
    f("translation_order", s.translationOrder);
    f("practice_directions", s.practiceDirections);
    f("practice_typed", s.practiceTyped);
    f("practice_sentence_front", s.practiceSentenceFront);
    f("practice_passages", s.practicePassages);
    f("read_cards_aloud", s.readCardsAloud);
    f("practice_card_order", s.practiceCardOrder);
    f("practice_cards_folded", s.practiceCardsFolded);
    f("practice_highlights", s.practiceHighlights);
    f("practice_highlights_on_again", s.practiceHighlightsOnAgain);
    f("practice_lookups", s.practiceLookups);
    f("define_in_context", s.defineInContext);
    f("practice_new_per_day", s.practiceNewPerDay);
    f("practice_order", s.practiceOrder);
    f("card_flip", s.cardFlip);
    f("card_flip_ms", s.cardFlipMs);
    f("card_next", s.cardNext);
    f("card_next_ms", s.cardNextMs);
    f("card_motion", s.cardMotion);
    f("card_font", s.cardFont);
    f("card_text_pct", s.cardTextPct);
    f("card_width", s.cardWidth);
    f("card_height", s.cardHeight);
    f("word_list_sort", s.wordListSort);
    f("word_list_columns", s.wordListColumns);
    f("word_list_columns_wide", s.wordListColumnsWide);
    f("gemini_wait_ms", s.geminiWaitMs);
    f("lm_studio_wait_ms", s.lmStudioWaitMs);
    f("last_folder", s.lastFolder);
    f("shortcuts", s.shortcuts);
    f("mouse_shortcuts", s.mouseShortcuts);
    f("library_folders", s.libraryFolders);
}

void get(const QJsonObject& o, const char* k, QString& v) { if (o.value(QLatin1String(k)).isString()) v = o.value(QLatin1String(k)).toString(); }
void get(const QJsonObject& o, const char* k, bool& v) { if (o.value(QLatin1String(k)).isBool()) v = o.value(QLatin1String(k)).toBool(); }
void get(const QJsonObject& o, const char* k, int& v) { if (o.value(QLatin1String(k)).isDouble()) v = o.value(QLatin1String(k)).toInt(); }
void get(const QJsonObject& o, const char* k, QByteArray& v)
{
    if (o.value(QLatin1String(k)).isString()) v = QByteArray::fromBase64(o.value(QLatin1String(k)).toString().toLatin1());
}
void get(const QJsonObject& o, const char* k, QStringList& v)
{
    if (!o.value(QLatin1String(k)).isArray()) return;
    v.clear();
    for (const QJsonValue& x : o.value(QLatin1String(k)).toArray()) v << x.toString();
}

void put(QJsonObject& o, const char* k, const QString& v) { o[QLatin1String(k)] = v; }
void put(QJsonObject& o, const char* k, bool v) { o[QLatin1String(k)] = v; }
void put(QJsonObject& o, const char* k, int v) { o[QLatin1String(k)] = v; }
void put(QJsonObject& o, const char* k, const QByteArray& v) { o[QLatin1String(k)] = QString::fromLatin1(v.toBase64()); }
void put(QJsonObject& o, const char* k, const QStringList& v) { o[QLatin1String(k)] = QJsonArray::fromStringList(v); }

}  // namespace

QString Settings::librarySortOrderName(const QString& sort, bool reversed)
{
    // Each sort's own way first: names A to Z, the newest first, the most read first. Short, so the library's top row
    // fits a narrow window in Spanish too ("Más recientes", not "Más recientes primero").
    if (sort == QLatin1String("title") || sort == QLatin1String("author") || sort == QLatin1String("language"))
        return reversed ? QCoreApplication::translate("Settings", "Z to A") : QCoreApplication::translate("Settings", "A to Z");
    if (sort == QLatin1String("progress"))
        return reversed ? QCoreApplication::translate("Settings", "Least Read") : QCoreApplication::translate("Settings", "Most Read");
    return reversed ? QCoreApplication::translate("Settings", "Oldest") : QCoreApplication::translate("Settings", "Newest");
}

QHash<int, int> Settings::customRanks() const
{
    QHash<int, int> out;
    for (const QString& s : libraryCustomOrder)
        if (const int id = s.toInt(); id > 0 && !out.contains(id)) out.insert(id, int(out.size()));
    return out;
}

QList<int> Settings::moveBooks(QList<int> all, const QList<int>& moving, int anchor, bool after)
{
    if (moving.isEmpty() || moving.contains(anchor)) return all;
    QList<int> taken;   // in the order shown, whatever order they were picked in
    for (int id : std::as_const(all))
        if (moving.contains(id)) taken << id;
    all.removeIf([&moving](int id) { return moving.contains(id); });
    qsizetype at = all.indexOf(anchor);
    if (at < 0) at = all.size();
    else if (after) ++at;
    for (int id : std::as_const(taken)) all.insert(at++, id);
    return all;
}

void Settings::setCustomOrder(const QList<int>& ids)
{
    libraryCustomOrder.clear();
    for (int id : ids) libraryCustomOrder << QString::number(id);
}

QStringList Settings::translationOrderKeys()
{
    // A phone build without the offline sentence translator leaves that one out.
    return {QStringLiteral("gemini"), QStringLiteral("lmstudio"), QStringLiteral("dictionary"), QStringLiteral("translator")};
}

QStringList Settings::translationOrderOrDefault() const
{
    // The keys chosen first (unknown or repeated ones left out), then any not named yet in the usual order.
    QStringList out;
    const QStringList known = translationOrderKeys();
    for (const QString& k : translationOrder)
        if (known.contains(k) && !out.contains(k)) out << k;
    for (const QString& k : known)
        if (!out.contains(k)) out << k;
    return out;
}

bool Settings::load(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    fields(*this, [&](const char* k, auto& v) { get(o, k, v); });
    // Offline Only (before 2026-11-23) was the same as Use Gemini off: a file saved with it on keeps Gemini off.
    if (o.value(QLatin1String("offline_only")).toBool()) useGemini = false;
    // Add Highlighted Words to the Word List on again, once (see practiceHighlightsOnAgain); turned off after this, it
    // stays off.
    if (!o.contains(QLatin1String("practice_highlights_on_again"))) practiceHighlights = true;
    practiceHighlightsOnAgain = true;
    // The statistics' cards were arranged for an earlier look: they lie as designed once more, what was hidden stays so.
    if (o.value(QLatin1String("stats_look")).toInt(1) < 2) core::stats::freshLayout(statsOrder, statsStyles, statsWide);
    statsLook = 2;
    // Keep values sane even if the file was edited by hand.
    look.clamp();
    readingSpeed = qBound(200, readingSpeed, 6000);
    practiceNewPerDay = qBound(0, practiceNewPerDay, 500);
    libraryZoomPct = qBound(50, libraryZoomPct, 250);
    pageTurnMs = qBound(100, pageTurnMs, 1000);
    if (!core::languages::readerLanguages().contains(readerLanguage)) readerLanguage = QStringLiteral("en");
    speechRatePct = qBound(-100, speechRatePct, 100);
    speechVolumePct = qBound(0, speechVolumePct, 100);
    const QStringList styles{"none", "slide", "cover", "fade", "curl", "uncover", "flip", "card"};
    if (!styles.contains(pageTurn)) pageTurn = QStringLiteral("none");
    // The keys of PageView::motions().
    const QStringList motions{"smooth", "even", "gentle", "soft", "quick", "snappy", "rounded", "speeding", "ease", "strong", "overshoot", "windup",
                              "springy", "bounce"};
    if (!motions.contains(pageTurnMotion)) pageTurnMotion = QStringLiteral("smooth");
    if (!styles.contains(cardFlip)) cardFlip = QStringLiteral("card");
    if (!styles.contains(cardNext)) cardNext = QStringLiteral("slide");
    if (!motions.contains(cardMotion)) cardMotion = QStringLiteral("smooth");
    cardFlipMs = qBound(100, cardFlipMs, 1000);
    cardNextMs = qBound(100, cardNextMs, 1000);
    cardTextPct = qBound(60, cardTextPct, 200);
    cardWidth = cardWidth <= 0 ? 0 : qBound(320, cardWidth, 4000);
    cardHeight = cardHeight <= 0 ? 0 : qBound(160, cardHeight, 4000);
    {
        QStringList keep;
        for (const QString& d : practiceDirections)
            // The kinds offered: Definition → Word was taken out (the owner's request, 2026-12-16), Sentence With a Gap
            // before it (2026-12-10); a choice saved with them goes.
            if (QStringList{"recognize", "recall"}.contains(d) && !keep.contains(d)) keep << d;
        // One side shows first (Show First): of both saved before, the book's language.
        practiceDirections = keep.isEmpty() || keep.size() > 1 ? QStringList{QStringLiteral("recognize")} : keep;
    }
    practicePassages = true;   // always practised now
    while (recentThemes.size() > 4) recentThemes.removeLast();
    return true;
}

bool Settings::save(const QString& path) const
{
    QJsonObject o;
    fields(const_cast<Settings&>(*this), [&](const char* k, auto& v) { put(o, k, v); });
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}
