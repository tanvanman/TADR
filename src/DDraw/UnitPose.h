#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

// Owned renderer data only. No engine pointers, COB execution or simulation writes.
namespace UnitPose
{
    constexpr unsigned MaxPieces=256;
    struct Vec3 { float x=0,y=0,z=0; };
    using Matrix=std::array<float,12>; // three row-major vec4s
    struct Joint { int parent=-1; std::array<int32_t,3> offset={}; };
    struct Fields
    {
        std::array<int32_t,3> move={};
        std::array<uint16_t,3> turn={};
        uint8_t flags=1;
    };
    struct Skeleton { std::vector<Joint> joints; unsigned base=0; };
    struct Sample
    {
        uint64_t identity=0,model=0,epoch=0;
        uint32_t tick=0;
        int64_t tickStart=0;
        std::array<uint16_t,3> body={}; // engine X/Y/Z order, already remapped
        std::vector<Fields> pieces;
    };
    struct Result
    {
        std::vector<Matrix> matrices;
        std::vector<uint8_t> flags;
        bool interpolated=false;
    };
    bool Validate(const Skeleton& skeleton);
    bool Compose(const Skeleton& skeleton,const Sample& current,const Sample* previous,
                 int64_t now,int64_t frequency,bool interpolate,Result& result);
    Vec3 Transform(const Matrix& matrix,const Vec3& vertex);
    // Derived from Code-Herder's MIT tagpu_posemath.h. See GpuModels.LICENSE.txt.
    Matrix Local(const std::array<uint16_t,3>& turns,const Vec3& translation);
    Matrix Multiply(const Matrix& parent,const Matrix& local);
}
