#include "BookThemes.h"

#include <Fnv1a.h>

#include <algorithm>
#include <cmath>

namespace themes {
namespace {
struct Alias {
  std::string_view from;
  std::string_view to;
};

// Spellings of one genre. Looked up after the plural "s" and a trailing
// "fiction" are gone.
constexpr Alias TAG_ALIASES[] = {
    {"juvenile", "children"},
    {"childrens", "children"},
    {"paranormal", "supernatural"},
    {"occult", "supernatural"},
    {"ghost", "supernatural"},
    {"spy", "espionage"},
    {"humour", "humor"},
    {"humorou", "humor"},
    {"noir", "crime"},
    {"sci-fi", "science fiction"},
    {"scifi", "science fiction"},
    {"sf", "science fiction"},
    {"ciencia ficción", "science fiction"},
    {"autobiography", "biography"},
    {"memoir", "biography"},
    {"police procedural", "detective"},
    {"private investigator", "detective"},
    {"amateur sleuth", "detective"},
    {"military", "war"},
    {"dystopia", "dystopian"},
    {"politic", "politics"},
    {"political", "politics"},
    {"legal", "law"},
    {"love", "romance"},
    {"detective and mystery", "mystery"},
    {"ya", "young adult"},
    {"teen", "young adult"},
    {"kid", "children"},
    {"cookery", "cooking"},
    {"cookbook", "cooking"},
    {"food", "cooking"},
    {"poem", "poetry"},
    {"verse", "poetry"},
    {"play", "drama"},
    {"lgbtq+", "lgbtq"},
    {"lgbt", "lgbtq"},
    {"gay", "lgbtq"},
    {"lesbian", "lgbtq"},
    {"queer", "lgbtq"},
    {"self help", "self-help"},
    {"personal growth", "self-help"},
    {"personal development", "self-help"},
    {"spaceship", "space"},
    {"space opera", "space"},
    {"maritime", "sea"},
    {"nautical", "sea"},
    {"sea & ocean", "sea"},
    {"post-apocalyptic", "dystopian"},
    {"apocalyptic", "dystopian"},
};

// A longer tag ending in one of these is that genre too: "epic fantasy",
// "historical romance", "cozy mystery".
constexpr std::string_view BROAD_TAGS[] = {
    "science fiction", "fantasy", "romance", "mystery",   "thriller", "horror", "crime",
    "suspense",        "history", "drama",   "biography", "poetry",   "humor",  "adventure",
};

// Tags that fit half the shelf, or describe the file rather than the book.
constexpr std::string_view VAGUE_TAGS[] = {
    "fiction",      "general",  "adult",         "novel",   "novela",   "contemporary", "literary",
    "place",        "europe",   "great britain", "english", "american", "united state", "literary collection",
    "media tie-in", "text",     "body",          "self",    "growth",   "personal",     "requested",
    "amp",          "ebook",    "book",          "story",   "tale",     "short",        "british",
    "nonfiction",   "non-fiction", "non",       "england",  "other",    "type",         "genre",
    "unknown",      "best",     "bestseller",    "series",
};

// Blurb word to theme. Themes share their names with tags, so a book with no
// tags at all can still match one that has them.
constexpr Alias BLURB_WORDS[] = {
    {"spy", "espionage"},           {"spies", "espionage"},         {"mi5", "espionage"},
    {"mi6", "espionage"},           {"cia", "espionage"},           {"kgb", "espionage"},
    {"espionage", "espionage"},     {"detective", "detective"},     {"detectives", "detective"},
    {"inspector", "detective"},     {"superintendent", "detective"}, {"sleuth", "detective"},
    {"sleuths", "detective"},       {"murder", "murder"},           {"murders", "murder"},
    {"murdered", "murder"},         {"murderer", "murder"},         {"killer", "murder"},
    {"killing", "murder"},          {"corpse", "murder"},           {"homicide", "murder"},
    {"crime", "crime"},             {"crimes", "crime"},            {"criminal", "crime"},
    {"heist", "crime"},             {"gangster", "crime"},          {"mystery", "mystery"},
    {"mysteries", "mystery"},       {"thriller", "thriller"},       {"ghost", "supernatural"},
    {"ghosts", "supernatural"},     {"ghostly", "supernatural"},    {"haunted", "supernatural"},
    {"haunting", "supernatural"},   {"supernatural", "supernatural"}, {"paranormal", "supernatural"},
    {"occult", "supernatural"},     {"demon", "supernatural"},      {"demons", "supernatural"},
    {"demonic", "supernatural"},    {"curse", "supernatural"},      {"cursed", "supernatural"},
    {"vampire", "vampire"},         {"vampires", "vampire"},        {"dracula", "vampire"},
    {"horror", "horror"},           {"horrors", "horror"},          {"terrifying", "horror"},
    {"macabre", "horror"},          {"medieval", "medieval"},       {"knight", "medieval"},
    {"knights", "medieval"},        {"castle", "medieval"},         {"crusade", "medieval"},
    {"crusades", "medieval"},       {"plantagenet", "medieval"},    {"king", "royalty"},
    {"kings", "royalty"},           {"queen", "royalty"},           {"throne", "royalty"},
    {"prince", "royalty"},          {"princess", "royalty"},        {"war", "war"},
    {"wars", "war"},                {"battle", "war"},              {"battlefield", "war"},
    {"army", "war"},                {"soldier", "war"},             {"soldiers", "war"},
    {"regiment", "war"},            {"spaceship", "space"},         {"starship", "space"},
    {"planet", "space"},            {"planets", "space"},           {"galaxy", "space"},
    {"mars", "space"},              {"martian", "space"},           {"martians", "space"},
    {"alien", "alien"},             {"aliens", "alien"},            {"xenomorph", "alien"},
    {"xenomorphs", "alien"},        {"extraterrestrial", "alien"},  {"cyberspace", "cyberpunk"},
    {"hacker", "cyberpunk"},        {"hackers", "cyberpunk"},       {"cyberpunk", "cyberpunk"},
    {"dystopian", "dystopian"},     {"dystopia", "dystopian"},      {"apocalypse", "dystopian"},
    {"apocalyptic", "dystopian"},   {"multiverse", "time travel"},  {"magic", "magic"},
    {"magical", "magic"},           {"wizard", "magic"},            {"wizards", "magic"},
    {"witch", "magic"},             {"witches", "magic"},           {"sorcery", "magic"},
    {"enchanted", "magic"},         {"ocean", "sea"},               {"whale", "sea"},
    {"sailor", "sea"},              {"sailors", "sea"},             {"voyage", "sea"},
    {"shipwreck", "sea"},           {"shipwrecked", "sea"},         {"pirate", "sea"},
    {"pirates", "sea"},             {"wilderness", "wilderness"},   {"forest", "wilderness"},
    {"arctic", "wilderness"},       {"expedition", "wilderness"},   {"romance", "romance"},
    {"marriage", "romance"},        {"courtship", "romance"},       {"lovers", "romance"},
    {"boarding", "school"},         {"college", "school"},          {"university", "school"},
    {"philosophy", "philosophy"},   {"philosopher", "philosophy"},  {"philosophical", "philosophy"},
    {"stoic", "philosophy"},        {"stoicism", "philosophy"},     {"buddhism", "philosophy"},
    {"buddhist", "philosophy"},     {"bible", "religion"},          {"christian", "religion"},
    {"faith", "religion"},          {"lawyer", "law"},              {"attorney", "law"},
    {"courtroom", "law"},           {"trial", "law"},               {"president", "politics"},
    {"presidential", "politics"},   {"senator", "politics"},        {"election", "politics"},
    {"police", "detective"},        {"satire", "humor"},            {"satirical", "humor"},
    {"hilarious", "humor"},         {"bookshop", "bookshop"},       {"bookstore", "bookshop"},
    {"bookseller", "bookshop"},     {"recipe", "cooking"},          {"recipes", "cooking"},
    {"chef", "cooking"},            {"cooking", "cooking"},         {"poems", "poetry"},
    {"poetry", "poetry"},           {"poet", "poetry"},             {"cowboy", "western"},
    {"cowboys", "western"},         {"outlaw", "western"},          {"gunslinger", "western"},
    {"dragon", "fantasy"},          {"dragons", "fantasy"},         {"elves", "fantasy"},
    {"fantasy", "fantasy"},         {"physics", "science"},         {"scientist", "science"},
    {"scientists", "science"},      {"biology", "science"},         {"evolution", "science"},
    {"football", "sport"},          {"baseball", "sport"},          {"basketball", "sport"},
    {"cricket", "sport"},           {"athlete", "sport"},           {"olympic", "sport"},
    {"memoir", "biography"},        {"biography", "biography"},     {"entrepreneur", "business"},
    {"startup", "business"},        {"investing", "business"},      {"economics", "business"},
    {"musician", "music"},          {"composer", "music"},          {"jazz", "music"},
    {"painter", "art"},             {"painting", "art"},            {"artist", "art"},
    {"psychology", "psychology"},   {"psychologist", "psychology"}, {"robot", "science fiction"},
    {"robots", "science fiction"},  {"android", "science fiction"}, {"comedy", "humor"},
    {"funny", "humor"},             {"empire", "history"},          {"historian", "history"},
    {"viking", "medieval"},         {"vikings", "medieval"},        {"queer", "lgbtq"},
    {"gay", "lgbtq"},               {"lesbian", "lgbtq"},           {"trans", "lgbtq"},
};

// A term only a few books share would otherwise outweigh several ordinary ones.
constexpr float MAX_RARITY = 3.0f;
constexpr float BLURB_WEIGHT = 0.5f;
// Brings a close match to about 1, and stops a book with one tag matching everything.
constexpr float SCORE_SCALE = 1.0f / 2.6f;
constexpr float MIN_OTHER_NORM = 1.7f;

uint16_t termId(const std::string_view name) {
  const uint32_t hash = fnv1a::hash(name.data(), name.size());
  return static_cast<uint16_t>(hash ^ (hash >> 16));
}

char lower(const char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; }

std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '.')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '.')) text.remove_suffix(1);
  return text;
}

std::string_view singular(std::string_view text) {
  if (text.size() > 3 && text.back() == 's' && text[text.size() - 2] != 's') text.remove_suffix(1);
  return text;
}

bool isTagSeparator(const char c) {
  return c == ',' || c == ';' || c == '/' || c == '&' || c == '(' || c == ')' || c == '|';
}

// false when full or already there
template <size_t N>
bool addTerm(std::array<uint16_t, N>& terms, uint8_t& count, const uint16_t term) {
  if (count >= N || std::find(terms.begin(), terms.begin() + count, term) != terms.begin() + count) return false;
  terms[count++] = term;
  return true;
}
}  // namespace

float BookTerms::weight(const uint16_t term) const {
  for (size_t i = 0; i < count(); ++i) {
    if (terms[i] == term) return i < tagCount ? 1.0f : BLURB_WEIGHT;
  }
  return 0.0f;
}

void Collector::subjectText(const char* text, const size_t len) {
  for (size_t i = 0; i < len; ++i) {
    const char c = text[i];
    if (isTagSeparator(c)) {
      endTag();
    } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      if (!tag.empty() && tag.back() != ' ' && tag.size() < MAX_TAG_BYTES) tag.push_back(' ');
      // "Mystery & Detective - General", "England -- Fiction"
      for (const std::string_view joiner : {" - ", " -- ", " and "}) {
        if (tag.size() > joiner.size() && std::string_view(tag).ends_with(joiner)) {
          tag.resize(tag.size() - joiner.size());
          endTag();
        }
      }
    } else if (tag.size() < MAX_TAG_BYTES) {
      tag.push_back(lower(c));
    }
  }
}

void Collector::endSubject() { endTag(); }

void Collector::endTag() {
  tag = std::string(trim(tag));
  // "Children's stories", "Women’s fiction"
  for (const std::string_view possessive : {"'s", "’s"}) {
    const size_t at = tag.find(possessive);
    if (at != std::string::npos) tag.erase(at, possessive.size() - 1);
  }
  // "Mysteries", "Comedies"
  if (tag.size() > 4 && std::string_view(tag).ends_with("ies") && tag != "series") tag.replace(tag.size() - 3, 3, "y");
  addTag(singular(tag));
  tag.clear();
}

void Collector::addTag(std::string_view name) {
  // "Crime fiction", "Ghost stories", "Fairy tales"
  for (const std::string_view kind : {" fiction", " story", " tale", " novel"}) {
    if (name.ends_with(kind) && !name.ends_with("science fiction") && name != "fairy tale") {
      name.remove_suffix(kind.size());
      name = singular(trim(name));
      break;
    }
  }
  for (const auto& alias : TAG_ALIASES) {
    if (name == alias.from) {
      name = alias.to;
      break;
    }
  }
  if (name.size() < 3 || std::find(std::begin(VAGUE_TAGS), std::end(VAGUE_TAGS), name) != std::end(VAGUE_TAGS)) return;
  addTerm(tags, tagCount, termId(name));
  for (const auto& broad : BROAD_TAGS) {
    if (name.size() > broad.size() && name.ends_with(broad) && name[name.size() - broad.size() - 1] == ' ') {
      addTerm(tags, tagCount, termId(broad));
      break;
    }
  }
}

void Collector::blurbText(const char* text, const size_t len) {
  if (keptBlurb) {
    // Pieces hold whole characters, so stopping between two never splits one.
    if (keptBlurb->size() + len <= MAX_KEPT_BLURB) {
      keptBlurb->append(text, len);
    } else {
      keptBlurb = nullptr;
    }
  }
  for (size_t i = 0; i < len; ++i) {
    const char c = lower(text[i]);
    if (inMarkup) {  // blurbs are often escaped HTML
      inMarkup = c != '>';
    } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80) {
      if (wordLen < MAX_WORD_BYTES) word[wordLen] = c;
      if (wordLen <= MAX_WORD_BYTES) ++wordLen;  // one past the end marks a word too long to match
    } else {
      endWord();
      inMarkup = c == '<';
    }
  }
}

void Collector::endBlurb() {
  endWord();
  inMarkup = false;
}

void Collector::endWord() {
  if (wordLen > 0 && wordLen <= MAX_WORD_BYTES) {
    const std::string_view found(word, wordLen);
    for (const auto& entry : BLURB_WORDS) {
      if (entry.from == found) {
        addTerm(blurb, blurbCount, termId(entry.to));
        break;
      }
    }
  }
  wordLen = 0;
}

BookTerms Collector::finish() const {
  BookTerms book;
  book.tagCount = tagCount;
  std::copy_n(tags.begin(), tagCount, book.terms);
  for (size_t i = 0; i < blurbCount; ++i) {
    if (std::find(tags.begin(), tags.begin() + tagCount, blurb[i]) != tags.begin() + tagCount) continue;
    book.terms[book.tagCount + book.blurbCount++] = blurb[i];
  }
  return book;
}

void Matcher::addToLibrary(const BookTerms& other) {
  ++librarySize;
  for (size_t i = 0; i < book.count(); ++i) {
    if (other.weight(book.terms[i]) > 0) ++sharedBy[i];
  }
}

void Matcher::finishLibrary() {
  float sum = 0;
  for (size_t i = 0; i < book.count(); ++i) {
    rarity[i] = std::min(MAX_RARITY, std::log2(static_cast<float>(librarySize + 1) / std::max<uint16_t>(1, sharedBy[i])));
    const float weighted = book.weight(book.terms[i]) * rarity[i];
    sum += weighted * weighted;
  }
  norm = sum > 0 ? std::sqrt(sum) : 1.0f;
}

float Matcher::score(const BookTerms& other) const {
  float sum = 0;
  for (size_t i = 0; i < book.count(); ++i) {
    const float shared = other.weight(book.terms[i]);
    if (shared > 0) sum += book.weight(book.terms[i]) * shared * rarity[i] * rarity[i];
  }
  const float otherNorm =
      std::sqrt(static_cast<float>(other.tagCount) + BLURB_WEIGHT * BLURB_WEIGHT * static_cast<float>(other.blurbCount));
  return sum * SCORE_SCALE / (norm * std::max(MIN_OTHER_NORM, otherNorm));
}

}  // namespace themes
