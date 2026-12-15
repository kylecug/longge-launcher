#pragma once
#include <libtwl/gfx/gfxOam.h>
#include <libtwl/dma/dmaNitro.h>
#include <string.h>

/// @brief Class for managing oams and affine matrices.
class alignas(32) OamManager
{
  public:
    OamManager()
    {
        Clear();
    }

    gfx_oam_entry_t* AllocOams(u32 count)
    {
        _oamPtr -= count;
        return _oamPtr;
    }

    /// @brief The oam the next AllocOams hands out the entries below of, so a
    ///        caller can tell which entries a draw call took.
    gfx_oam_entry_t* PeekOams() const
    {
        return _oamPtr;
    }

    /// @brief How many affine matrices are left this frame.
    u32 GetFreeMatrixCount() const
    {
        return 32 - _mtxIdx;
    }

    gfx_oam_mtx_t* AllocMatrices(u32 count, u32& mtxId)
    {
        mtxId = _mtxIdx;
        gfx_oam_mtx_t* result = &_oamTable.mtxs[_mtxIdx];
        _mtxIdx += count;
        return result;
    }

    void Apply(vu16* dst);

    void Clear();

private:
    gfx_oam_table_t _oamTable alignas(32);
    gfx_oam_entry_t* _oamPtr;
    u32 _mtxIdx;
};
