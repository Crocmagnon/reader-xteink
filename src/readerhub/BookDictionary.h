#pragma once
#include <functional>
#include <string>

class OptionPopup;

// The dictionary of the open book: the one remembered for its language, else the global setting.
namespace readerhub {

// At the reader's opening: the book's dc:language.
void setBookLanguage(const std::string& tag);

// The folder to look up in, "" for none. Reads the card at each call.
const std::string& bookDictionary();
// What the last bookDictionary() gave, or "None": the menu row's value. Does not read the card.
const char* bookDictionaryLabel();

// The book has a language and the card a dictionary: the menus offer the choice.
bool offersDictionaryChoice();
// The menu's picker: the global setting, then the card's dictionaries. chosen() runs once a choice is
// made: it calls bookDictionary() again, under the render lock as the menu reads bookDictionaryLabel().
void showDictionaryChoice(OptionPopup& popup, std::function<void()> chosen);

}  // namespace readerhub
