module;
#include <scintilla/Scintilla.h>          // C API, plus our overlay's SCN_GETBKCOLOR
#include <scintilla/ScintillaTypes.h>
#include <scintilla/ScintillaMessages.h>
#include <scintilla/ScintillaStructures.h>
export module Scintilla;


export namespace Scintilla {
	using Scintilla::Message;
	using Scintilla::Notification;
	using Scintilla::FindOption; // ...one line per enum you use
	using Scintilla::operator|;
	using Scintilla::operator|=; // one line per name covers
	using Scintilla::operator&;
	using Scintilla::operator<<; // every overload
	using Scintilla::TextRangeFull;
	using Scintilla::Position;
#undef SCN_GETBKCOLOR
	constexpr auto SCN_GETBKCOLOR = 5000;
#undef SCI_AUTOCACTIVE
	constexpr auto SCI_AUTOCACTIVE = 2102;
#undef SCI_CALLTIPACTIVE
	constexpr auto SCI_CALLTIPACTIVE = 2202;
}
