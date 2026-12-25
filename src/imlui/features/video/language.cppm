// The language of a sound track as Lua sees it. Files name one in three letters (ISO 639-2, and that has two for some:
// "ger" and "deu"), a system may have made two of them; an app compares it with its own, "de".
export module imlui.features.video.language;

import std;

export namespace imlui::video {

/// `stored` as a BCP 47 tag, with a language's two letters where it has them: "deu", "ger" and "de" are "de", "ast" and
/// "pt-BR" stay. "" for one that says nothing ("und").
[[nodiscard]] std::string languageTag(std::string_view stored);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

constexpr std::size_t longCode = 3;
constexpr std::size_t shortCode = 2;
/// Three letters, then the two they are in a tag (Unicode's language aliases): sorted.
constexpr std::string_view languageCodes =
    "aaraaabkabadpdzafrafakaakalbsqalssqamhamaraararbararganarmhyasmasavaavaveaeaymayayrayazeazazjazbakbabambmbaqeu"
    "belbebenbnbisbibodbobosbsbrebrbulbgburmycatcacescschachchecechizhchucuchvcvclssacmnzhcorkwcoscocrecrcwdcrcymcy"
    "czecsdandadeudedivdvdrhmndutnldzodzekketellelengenepoeoeskikesteteuseueweeefaofofasfafatakfijfjfinfifrafrfrefr"
    "fryfyfucfffulffgazomgeokagerdeglagdglegaglgglglvgvgreelgrngnguggngujguhaththauhahebheherhzhinhihmohohrvhrhunhu"
    "hyehyiboigiceisidoioiiiiiikeiuikuiuileieinaiaindidipkikislisitaitjavjvjawjvjpnjakalklkanknkaskskatkakaukrkazkk"
    "khkmnkhmkmkikkikinrwkirkykmrkuknckrkngkgkomkvkonkgkorkokpvkvkuakjkurkulaololatlalavlvlimlilinlnlitltltzlblublu"
    "luglglvslvmacmkmahmhmalmlmaomimarmrmaymsmkdmkmlgmgmltmtmolromonmnmrimimsamsmyamynaunanavnvnblnrndendndongnepne"
    "nldnlnnonnnobnbnornonpinenyanyociocojgojojiojoriorormomoryorossospanpapbupsperfapesfaplipipltmgpolplporptprpgu"
    "puspsqueququzqurohrmronrorumrorunrnrusrusagsgsansasccsrscrhrsinsislksksloskslvslsmesesmosmsnasnsndsdsomsosotst"
    "spaessqisqsrcscsrdscsrpsrsswsssunsuswaswswesvswhswtahtytamtatatttteltetgktgthathtibbotirtitontotsntntsotstuktk"
    "turtrtwiakuigugukrukurduruzbuzuznuzvenvevievivolvowelcywlnwawolwoxhoxhyddyiyidyiyoryozhazazhozhzsmmszulzuzybza";
static_assert(languageCodes.size() % (longCode + shortCode) == 0);

} // namespace

std::string languageTag(std::string_view stored) {
    const std::size_t end = std::min(stored.find_first_of("-_"), stored.size());
    std::string language{stored.substr(0, end)};
    for (char& c : language)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (language == "und") return {};
    if (language.size() == longCode)
        for (std::size_t at = 0; at < languageCodes.size(); at += longCode + shortCode)
            if (languageCodes.substr(at, longCode) == language) {
                language = languageCodes.substr(at + longCode, shortCode);
                break;
            }
    for (const char c : stored.substr(end)) // a region
        language += c == '_' ? '-' : c;
    return language;
}

} // namespace imlui::video
