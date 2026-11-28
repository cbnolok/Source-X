/**
* @file CUOInstall.h
* @brief Handler for UO files.
*/

#ifndef _INC_CUOINSTALL_H
#define _INC_CUOINSTALL_H

#include "../game/uo_files/CUOVersionBlock.h"
#include "../game/uo_files/CUOTiledata.h"
#include "../game/uo_files/CUOIndexRec.h"
#include "../game/uo_files/CUOMapList.h"
#include "../game/uo_files/CUOMobtypes.h"
#include "sphere_library/CSFile.h"
#include <array>
#include <memory>
#include <string>

class CUOMultiSource;
struct CUOMapBlock;
namespace uofiles
{
	class MapUopFile;
	struct HousingTables;
}


////////////////////////////////////////////////////////

// Opens a mapNLegacyMUL.uop with uofiles: the chunks of map iMap, any package version and codec. Logs why it failed
//  and returns nullptr.
std::unique_ptr<uofiles::MapUopFile> OpenMapUop(lpctstr ptcPath, int iMap);

// Reads the terrain block uiBlockIndex of map iMap from its mapNLegacyMUL.uop. False when the block is not in the
//  file, or (logged) when it can't be read.
bool ReadMapUopBlock(const uofiles::MapUopFile& file, int iMap, uint uiBlockIndex, CUOMapBlock& block);

// Reads the terrain block uiBlockIndex from a mapN.mul. False when the file ends before the whole block, or on an
//  error (logged by the file).
bool ReadMapMulBlock(const CSFile& file, uint uiBlockIndex, CUOMapBlock& block);

extern struct CUOInstall
{
	// "Software\\Origin Worlds Online\\Ultima Online\\1.0"
	// bool m_fFullInstall;	// Are all files avail ?
private:
	CSString m_sPreferPath;	// Prefer path in which to choose the files. (look here FIRST)
	CSString m_sExePath;		// Files that are installed. "ExePath"
	CSString m_sCDPath;		// For files that may still be on the CD. "InstCDPath"
public:
	CSFile m_File[ VERFILE_QTY ];	// Get our list of files we need to access.
	VERFILE_FORMAT m_FileFormat[ VERFILE_QTY ]; // File format versions

	CSFile	m_Maps[MAP_SUPPORTED_QTY];			// mapX.mul or mapXLegacyMUL.uop (then also open in m_pMapUop)
	CSFile	m_Mapdif[MAP_SUPPORTED_QTY];		// mapdifX.mul
	CSFile	m_Mapdifl[MAP_SUPPORTED_QTY];		// mapdiflX.mul
	CSFile	m_Statics[MAP_SUPPORTED_QTY];		// staticsX.mul
	CSFile	m_Staidx[MAP_SUPPORTED_QTY];		// staidxX.mul
	CSFile	m_Stadif[MAP_SUPPORTED_QTY];		// stadifX.mul
	CSFile	m_Stadifi[MAP_SUPPORTED_QTY];		// stadifiX.mul
	CSFile	m_Stadifl[MAP_SUPPORTED_QTY];		// stadiflX.mul
    CUOTiledata m_tiledata;
    CUOMobTypes m_mobtypes;

private:
	std::unique_ptr<CUOMultiSource> m_pMultiSource;	// multi.idx/multi.mul and MultiCollection.uop, read by uofiles.
	std::unique_ptr<uofiles::MapUopFile> m_pMapUop[MAP_SUPPORTED_QTY];	// The mapXLegacyMUL.uop of m_Maps; null for mapX.mul.

public:
	CSString GetFullExePath( lpctstr pszName = nullptr ) const;
	CSString GetFullCDPath( lpctstr pszName = nullptr ) const;

public:
	bool FindInstall();
	void DetectMulVersions();
	VERFILE_TYPE OpenFiles( ullong ullMask );
	bool OpenFile( CSFile & file, lpctstr pszName, word wFlags );
	bool OpenFile( VERFILE_TYPE i );
	void CloseFiles();

	static lpctstr GetBaseFileName( VERFILE_TYPE i );
	CSFile * GetMulFile( VERFILE_TYPE i );
	VERFILE_FORMAT GetMulFormat( VERFILE_TYPE i );

	void SetPreferPath( lpctstr pszName );
	CSString GetPreferPath( lpctstr pszName = nullptr ) const;

	bool ReadMulIndex( VERFILE_TYPE fileindex, VERFILE_TYPE filedata, dword id, CUOIndexRec & Index );
	bool ReadMulData( VERFILE_TYPE filedata, const CUOIndexRec & Index, void * pData );

	bool ReadMulIndex(CSFile &file, dword id, CUOIndexRec &Index);
	bool ReadMulData(CSFile &file, const CUOIndexRec &Index, void * pData);

	const CUOMultiSource& GetMultiSource() const noexcept;
	// The map package of map file iMapFile, read by uofiles; nullptr when the map is a mapX.mul or is not open.
	const uofiles::MapUopFile* GetMapUop(int iMapFile) const noexcept;

	// The paths of the txt files of the house design tables (doors.txt...), by uofiles::HousingTileType - 1; an empty
	//  path for a file not found.
	using HouseDesignPaths = std::array<std::string, 7>;
	// Reads the tables of the house design tool (for CItemMultiCustom): each from its txt file, looked for as the other
	//  client files, else from housing.bin of MultiCollection.uop. Logs what it can't read.
	void ReadHouseDesignTables(uofiles::HousingTables& tables);
	// The same, from the given txt files and MultiCollection.uop (pMultiSource; nullptr for none):
	//  - a table whose txt file is given is read from it only. When the file can't be read the error is logged and the
	//    table is left empty; the cells and lines it can't read are logged, and the pieces with no FeatureMask;
	//  - the tables with no txt file are read from housing.bin, their feature masks converted to the txt form
	//    (uofiles::housing_text_feature_mask). The tables in neither form are logged and left empty.
	static void ReadHouseDesignTables(uofiles::HousingTables& tables, const HouseDesignPaths& txtPaths,
		const CUOMultiSource* pMultiSource);

private:
	bool OpenMultiCollection();

public:
	CUOInstall();
	~CUOInstall();

    CUOInstall(const CUOInstall& copy) = delete;
    CUOInstall& operator=(const CUOInstall& other) = delete;
} g_Install;

///////////////////////////////////////////////////////////////////////////////

extern class CVerDataMul
{
	// Find verison diffs to the files listed.
	// Assume this is a sorted array of some sort.
public:
	static const char *m_sClassName;
	std::vector<CUOVersionBlock> m_Data;
private:
	int QCompare( size_t left, dword dwRefIndex ) const;
	void QSort( size_t left, size_t right );
public:
	size_t GetCount() const;
	const CUOVersionBlock * GetEntry( size_t i ) const;
	void Unload();
	void Load( CSFile & file );
	bool FindVerDataBlock( VERFILE_TYPE type, dword id, CUOIndexRec & Index ) const;

public:
	CVerDataMul();
	~CVerDataMul();

    CVerDataMul(const CVerDataMul& copy) = delete;
    CVerDataMul& operator=(const CVerDataMul& other) = delete;
} g_VerData;

#endif	// _INC_CUOINSTALL_H
