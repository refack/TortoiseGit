// testCOM.js - javascript file
// test script for the GitWCRev COM/Automation-object

var properties = [
	"Revision", "Branch", "Date", "Author", "CommitCount", "HasModifications", "HasUnversioned", "IsWcTagged", "IsGitItem", "IsUnborn",
	"HasSubmodule", "HasSubmoduleModifications", "HasSubmoduleUnversioned", "IsSubmoduleUp2Date"
];
var paths = [".", "..", "main.cpp", "..\\.."];
var filesystem = new ActiveXObject("Scripting.FileSystemObject");

for (var ignoreSubmodules = 0; ignoreSubmodules <= 1; ++ignoreSubmodules) {
	for (var i = 0; i < paths.length; ++i) {
		var wcrev = new ActiveXObject("GitWCRev.object");
		wcrev.GetWCInfo(filesystem.GetAbsolutePathName(paths[i]), ignoreSubmodules);

		var lines = [paths[i] + (ignoreSubmodules ? " (without submodules)" : "")];
		for (var p = 0; p < properties.length; ++p)
			lines.push(properties[p] + " = " + wcrev[properties[p]]);
		WScript.Echo(lines.join("\n") + "\n");
	}
}
