module;
#include "stdafx.h"



export module ResizableColumnsListCtrl;
import ColumnManager;
import Registry;


export template <typename BaseType> class CResizableColumnsListCtrl : public BaseType
{
protected:
	bool			m_bAllowHiding{};

public:
	ColumnManager	m_ColumnManager;

	CResizableColumnsListCtrl()
		: BaseType()
		, m_bAllowHiding(true)
		, m_ColumnManager(this)
	{}

protected:
	DECLARE_MESSAGE_MAP()

	void OnDestroy()
	{
		SaveColumnWidths();
		BaseType::OnDestroy();
	}

	void OnHeaderDblClick(NMHDR* pNMHDR, LRESULT* pResult)
	{
		m_ColumnManager.OnHeaderDblClick(pNMHDR, pResult);
	}

	void OnColumnResized(NMHDR* pNMHDR, LRESULT* pResult)
	{
		m_ColumnManager.OnColumnResized(pNMHDR, pResult);
	}

	void OnColumnMoved(NMHDR* pNMHDR, LRESULT* pResult)
	{
		m_ColumnManager.OnColumnMoved(pNMHDR, pResult);

		BaseType::Invalidate(FALSE);
	}

	void OnContextMenuHeader(CWnd* pWnd, const CPoint point)
	{
		m_ColumnManager.OnContextMenuHeader(pWnd, point, !!BaseType::IsGroupViewEnabled());
	}

	void OnContextMenu(CWnd* pWnd, const CPoint point)
	{
		if (pWnd == BaseType::GetHeaderCtrl() && m_bAllowHiding)
			OnContextMenuHeader(pWnd, point);
		else if (pWnd == this && m_ContextMenuHandler)
			m_ContextMenuHandler(point);
	}

	// prevent users from extending our hidden (size 0) columns
	void OnHdnBegintrack(NMHDR* pNMHDR, LRESULT* pResult)
	{
		m_ColumnManager.OnHdnBegintrack(pNMHDR, pResult);
	}

	// prevent any function from extending our hidden (size 0) columns
	void OnHdnItemchanging(NMHDR* pNMHDR, LRESULT* pResult)
	{
		if (!m_ColumnManager.OnHdnItemchanging(pNMHDR, pResult))
			BaseType::Default();
	}

	using ContextMenuHandler = std::function<void(CPoint point)>;
	ContextMenuHandler m_ContextMenuHandler;

public:
	void Init()
	{
		CRegDWORD regFullRowSelect(L"Software\\TortoiseGit\\FullRowSelect", TRUE);
		DWORD exStyle = LVS_EX_HEADERDRAGDROP;
		if (static_cast<DWORD>(regFullRowSelect))
			exStyle |= LVS_EX_FULLROWSELECT;
		BaseType::SetExtendedStyle(BaseType::GetExtendedStyle() | exStyle);
	}

	void SetListContextMenuHandler(ContextMenuHandler pContextMenuHandler)
	{
		m_ContextMenuHandler = pContextMenuHandler;
	}

	void AdjustColumnWidths()
	{
		auto header = BaseType::GetHeaderCtrl();
		if (!header)
			return;
		const int maxcol = header->GetItemCount() - 1;
		for (int col = 0; col <= maxcol; col++)
			BaseType::SetColumnWidth(col, m_ColumnManager.IsRelevant(col) ? m_ColumnManager.GetWidth(col, true) : 0);
	}
	virtual void SaveColumnWidths()
	{
		auto header = BaseType::GetHeaderCtrl();
		if (!header)
			return;
		const int maxcol = header->GetItemCount() - 1;
		for (int col = 0; col <= maxcol; col++)
			if (m_ColumnManager.IsVisible(col))
				m_ColumnManager.ColumnResized(col);

		m_ColumnManager.WriteSettings();
	}
};

BEGIN_TEMPLATE_MESSAGE_MAP(CResizableColumnsListCtrl, BaseType, BaseType)
	ON_NOTIFY(HDN_BEGINTRACKA,		0, &CResizableColumnsListCtrl::OnHdnBegintrack)
	ON_NOTIFY(HDN_BEGINTRACKW,		0, &CResizableColumnsListCtrl::OnHdnBegintrack)
	ON_NOTIFY(HDN_ENDTRACK,			0, &CResizableColumnsListCtrl::OnColumnResized)
	ON_NOTIFY(HDN_ENDDRAG,			0, &CResizableColumnsListCtrl::OnColumnMoved)
	ON_NOTIFY(HDN_DIVIDERDBLCLICK,	0, &CResizableColumnsListCtrl::OnHeaderDblClick)
	ON_NOTIFY(HDN_ITEMCHANGINGA,	0, &CResizableColumnsListCtrl::OnHdnItemchanging)
	ON_NOTIFY(HDN_ITEMCHANGINGW,	0, &CResizableColumnsListCtrl::OnHdnItemchanging)
	ON_WM_DESTROY()
	ON_WM_CONTEXTMENU()
END_MESSAGE_MAP()
