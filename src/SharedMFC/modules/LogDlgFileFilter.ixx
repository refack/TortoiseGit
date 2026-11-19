export module LogDlgFileFilter;
import TGitPath;
import FilterHelper;

export class CLogDlgFileFilter : public CFilterHelper {
public:
	/// construction
	using CFilterHelper::CFilterHelper;

	/// assignment operator
	using CFilterHelper::operator=;

	/// compare filter specs
	using CFilterHelper::operator==;
	using CFilterHelper::operator!=;

	/// apply filter
	bool operator()(const CTGitPath& path) const
	{
		if (!IsFilterActive())
			return CalculateFinalResult(true);

		// we need to perform expensive string / pattern matching
		scratch.clear();

		scratch += path.GetGitPathString().c_str();
		if (!path.GetGitOldPathString().empty())
		{
			scratch += L'\n';
			scratch += path.GetGitOldPathString().c_str();
		}

		return CalculateFinalResult(Match(scratch));
	}
};


