export module tgit;

export import std;
export import wil;
export import gsl;
export import str_utils;
export import git_h;
export import CmdLineParser;
export import DarkModeHelper;
export import DebugOutput;
export import DirFileEnum;
export import GitCall;
export import GitHash;
export import GitRev;
export import LangDll;
export import PathUtils;
export import RIAA;
export import Registry;
export import TGitCache.CacheInterface;
export import TGitDataObject;
export import TGitPath;
export import TempFiles;
export import ThemeAPI;
export import grist;
export import invarients;
export import libgit2;

export import Colors;
export import misc_constants;
import DPIAware;


export namespace tgit {
	namespace fs = std::filesystem;
	using namespace std::literals;

	using namespace TGitH;
	using namespace GitCall;
	using namespace DebugOutput;
	using namespace ThemeAPI;
	using namespace misc_constants;
	using namespace TGitHash;
	using namespace TGitPath;
	using namespace TGitRev;
	using namespace RIAA;
	using namespace RegistryDep;
	using namespace TempFiles;
	using namespace PathUtils;
	using namespace DirFileEnum;
	using namespace TGitDataObject;
	using namespace TGitCache;
	using namespace grist;
	using ::CDPIAware;
}

export using namespace tgit;
