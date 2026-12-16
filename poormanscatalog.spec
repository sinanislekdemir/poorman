Name:           poormanscatalog
Version:        1.2.4
Release:        1%{?dist}
Summary:        Disk and path catalog creator

License:        GPL-3.0-only
URL:            https://github.com/sinanislekdemir/poorman
Source0:        poorman-%{version}.tar.gz

BuildRequires:  gcc-c++
BuildRequires:  make
BuildRequires:  qt5-qtbase-devel
BuildRequires:  qt5-qttools-devel
BuildRequires:  desktop-file-utils

%description
Poor Man's Catalog creates searchable indexes (catalogs) of disks, external
drives, DVDs and flash drives. Catalogs are stored in SQLite databases, so you
can keep a separate database per disk and search through it later without
plugging the disk back in.

%prep
%autosetup -n poorman-%{version}

%build
qmake-qt5 \
    QMAKE_CFLAGS="%{optflags}" \
    QMAKE_CXXFLAGS="%{optflags}" \
    QMAKE_LFLAGS="%{?__global_ldflags}" \
    -o build/Makefile PoorMansCatalog.pro
make -C build %{?_smp_mflags}

%install
install -Dpm0755 build/PoorMansCatalog %{buildroot}%{_bindir}/poormanscatalog
install -Dpm0644 additional/PoorMansCatalog.desktop \
    %{buildroot}%{_datadir}/applications/poormanscatalog.desktop
install -Dpm0644 additional/icon.png \
    %{buildroot}%{_datadir}/icons/hicolor/256x256/apps/PoorMansCatalog.png
sed -i 's|^Exec=.*|Exec=poormanscatalog|' \
    %{buildroot}%{_datadir}/applications/poormanscatalog.desktop

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/poormanscatalog.desktop

%files
%license LICENSE
%doc README.md
%{_bindir}/poormanscatalog
%{_datadir}/applications/poormanscatalog.desktop
%{_datadir}/icons/hicolor/256x256/apps/PoorMansCatalog.png

%changelog
* Wed Dec 16 2026 Sinan Islekdemir <sinan@islekdemir.com> - 1.2.4-1
- Include hidden files and directories when scanning and updating catalogs

* Wed Dec 16 2026 Sinan Islekdemir <sinan@islekdemir.com> - 1.2.3-1
- Added Update catalog from source to sync added, changed and removed files
- Preserve unchanged entries and thumbnails while refreshing changed files
- Fixed scanner database connection reuse and chunked stale entry deletion

* Wed Sep 30 2026 Sinan Islekdemir <sinan@islekdemir.com> - 1.2.2-1
- Modernized UI/UX: Monokai light/dark themes with proper palettes
- Dockable preview panel replaces the floating popup
- Inline file-name search with progress feedback; removed redundant dialog
- Fixed light-theme legibility and full-row selection highlighting

* Wed Sep 30 2026 Sinan Islekdemir <sinan@islekdemir.com> - 1.2.1-1
- Use Qt's built-in file dialogs to avoid broken native folder picker

* Wed Sep 30 2026 Sinan Islekdemir <sinan@islekdemir.com> - 1.2.0-1
- Initial RPM package
