#pragma once

// What a 3DO model file must hold before the engine may load and draw it. No engine or Windows
// dependency, so that test/model_file_test.cpp runs it offline. ModelGuard.h says where it is used.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "ByteClaims.h"
#include "LeBytes.h"

namespace ModelFile
{
	typedef std::vector<std::uint8_t> Bytes;

	// A piece. Every offset counts from the file's first byte, where the root piece is.
	const std::uint32_t kNode = 0x34;
	const std::uint32_t kOffVertexCount = 0x04, kOffFaceCount = 0x08, kOffSelection = 0x0C;
	const std::uint32_t kOffName = 0x1C, kOffVertices = 0x24, kOffFaces = 0x28, kOffSibling = 0x2C, kOffChild = 0x30;
	const std::uint32_t kVertex = 12;
	// A face, and the bits of its flags.
	const std::uint32_t kFace = 0x20;
	const std::uint32_t kOffPointCount = 0x04, kOffPoints = 0x0C, kOffTexture = 0x10, kOffFlags = 0x1C;
	const std::uint32_t kFlat = 1, kAnimated = 2, kTeam = 4;

	// THE LIMITS, the engine's own. Each drawing routine puts a piece's points on its stack, in room
	// for 2000 (0x458FA0, 0x459830, 0x459C70, 0x45A610, 0x4584D0, 0x4211D0), and those of one face in
	// room for 25, just below. The shaded one has a normal for each of 2000 faces too (0x459F72).
	const std::int32_t kMaxVertices = 2000;
	const std::int32_t kMaxFaces = 2000;
	const std::int32_t kMaxPoints = 25;
	// Every walk of the pieces calls itself for a sibling or for a child (0x4CB4C0, 0x42A140, 0x45AE80,
	// 0x45AEC0, 0x45B0A0, 0x4CB6A0 ...). The largest takes about 0x60 bytes of stack a piece, and the
	// exe has 1 MB: this many, one below another, take less than half of it.
	const std::uint32_t kMaxDepth = 4096;
	// What reads a face's points whatever their count: the shaded draw three, for the normal
	// (0x459F7D), and a unit on a slope the four corners of its selection box (0x48A4F5).
	const std::int32_t kNormalPoints = 3, kSelectionPoints = 4;

	using LeBytes::Read16;
	using LeBytes::Read32;
	using LeBytes::Write32;
	inline std::int32_t ReadInt(const std::uint8_t* at) { return static_cast<std::int32_t>(Read32(at)); }

	// What Mend() took out of the file.
	struct Result
	{
		bool unusable;                             // replaced whole by a piece with nothing to draw
		std::uint32_t pieces, vertices, faces;     // links cut, vertices and faces dropped
		std::uint32_t others;                      // a face's points past 25, names, selections, flags
		// Values changed that are no damage, which the game's own models have, and not counted in Mended():
		// the list of a face of fewer points than the draws read, moved to the end and lengthened, and the
		// selection of a piece without faces. The fit of a unit to the ground (0x48A490) reads the root piece's
		// selection face: none of these changes what it reads for any unit of OTA, Escalation, ProTA, Mayhem,
		// TA Zero or Twilight, as their 3885 models (model_file_test --files) show. The one root it changes
		// is a weapon's, which nothing fits to the ground. A unit of another mod can have such a root
		// (ModelGuard.h).
		std::uint32_t harmless;
		bool Mended() const { return unusable || pieces || vertices || faces || others; }
	};

	class Mender
	{
	public:
		explicit Mender(Bytes& file) : f(file), m_size(static_cast<std::uint32_t>(file.size())), m_claims(file.size()), m_result() {}

		Result Run()
		{
			if (m_size < kNode)
			{
				f.assign(kNode + 1, 0);
				f[0] = 1;
				Write32(&f[kOffSelection], 0xFFFFFFFFu);
				Write32(&f[kOffName], kNode);
				m_result.unusable = true;
				return m_result;
			}
			// An empty string, which also ends a name that the file does not. Longer point lists follow it.
			f.push_back(0);
			Pieces();
			// The engine turns every offset into a pointer in place, so the arrays it does that in, and the
			// vertices it negates, can lie neither over each other nor over a piece.
			for (const std::uint32_t node : m_nodes)
			{
				Array(node + kOffVertexCount, node + kOffVertices, kVertex, kMaxVertices, m_result.vertices);
				Array(node + kOffFaceCount, node + kOffFaces, kFace, kMaxFaces, m_result.faces);
			}
			for (const std::uint32_t node : m_nodes)
				Piece(node);
			return m_result;
		}

	private:
		// Each piece once: a link out of the file, or back to a piece already met, is cut.
		void Pieces()
		{
			struct Todo { std::uint32_t node, depth; };
			std::vector<Todo> todo(1, Todo{ 0, 1 });
			m_claims.Take(0, kNode);
			while (!todo.empty())
			{
				const Todo piece = todo.back();
				todo.pop_back();
				m_nodes.push_back(piece.node);
				for (const std::uint32_t link : { piece.node + kOffSibling, piece.node + kOffChild })
				{
					const std::uint32_t next = Read32(&f[link]);
					if (!next)
						continue;
					if (piece.depth < kMaxDepth && m_claims.Take(next, kNode))
						todo.push_back(Todo{ next, piece.depth + 1 });
					else
					{
						Write32(&f[link], 0);
						++m_result.pieces;
					}
				}
			}
		}

		// Cuts an array to what the file holds and the engine has room for; one over another is dropped.
		void Array(std::uint32_t countAt, std::uint32_t offsetAt, std::uint32_t each, std::int32_t most, std::uint32_t& dropped)
		{
			const std::int32_t count = ReadInt(&f[countAt]);
			const std::uint32_t at = Read32(&f[offsetAt]);
			std::int32_t keep = count < 0 ? 0 : count > most ? most : count;
			if (keep && !m_claims.Inside(at, static_cast<std::uint64_t>(keep) * each))
				keep = at < m_size ? static_cast<std::int32_t>((m_size - at) / each) : 0;
			if (keep && !m_claims.Take(at, keep * each))
				keep = 0;
			if (keep == count)
				return;
			dropped += count < 0 ? 1 : count - keep;
			Write32(&f[countAt], keep);
		}

		void Piece(std::uint32_t node)
		{
			// A piece with no name ends the search for the script's pieces, which reads every name (0x45A9F8).
			Name(node + kOffName, true);

			const std::uint32_t faces = Read32(&f[node + kOffFaces]);
			const std::int32_t count = ReadInt(&f[node + kOffFaceCount]), vertices = ReadInt(&f[node + kOffVertexCount]);
			const std::int32_t selection = ReadInt(&f[node + kOffSelection]);
			std::int32_t kept = 0, selected = -1;
			for (std::int32_t i = 0; i < count; ++i)
			{
				const std::uint32_t face = faces + i * kFace;
				if (!Face(face, vertices, Read32(&f[node + kOffVertices]), i == selection))
					continue;
				if (i == selection)
					selected = kept;
				if (kept != i)
					std::memcpy(&f[faces + kept * kFace], &f[face], kFace);
				++kept;
			}
			if (kept != count)
			{
				m_result.faces += count - kept;
				Write32(&f[node + kOffFaceCount], kept);
			}
			if (selected != selection)
			{
				// Moved along with its face, it is no damage of its own. Nor is one in a piece without faces:
				// four of the game's own models have it.
				if (selected == -1 && count)
					++m_result.others;
				else if (!count)
					++m_result.harmless;
				Write32(&f[node + kOffSelection], selected);
			}
		}

		// False: not a face that can be drawn.
		bool Face(std::uint32_t face, std::int32_t vertices, std::uint32_t vertexAt, bool selection)
		{
			std::int32_t points = ReadInt(&f[face + kOffPointCount]);
			// The sort of the faces by height divides by the count (0x4CB40C, 0x4CB43C). The selection box
			// stays out of it, at the head of the list.
			if (points < 0 || (!points && !selection) || !vertices)
				return false;
			if (points > kMaxPoints)
			{
				points = kMaxPoints;
				Write32(&f[face + kOffPointCount], points);
				++m_result.others;
			}
			const std::uint32_t list = Read32(&f[face + kOffPoints]);
			if (points && !Good(list, points, vertices))
				return false;
			const std::int32_t read = selection ? kSelectionPoints : kNormalPoints;
			// The selection box's are read in the file's own vertices, so one that names none but stays in
			// the file does no harm: a unit of TA Zero's has it, and tilts on a slope by what is there.
			const std::uint32_t there = !selection ? vertices : vertexAt < m_size ? (m_size - vertexAt) / kVertex : 0;
			if (points < read && !Good(list, read, there))
			{
				const std::uint32_t longer = static_cast<std::uint32_t>(f.size());
				std::uint32_t point = 0;
				for (std::int32_t i = 0; i < read; ++i)
				{
					if (i < points)
						point = Read16(&f[list + i * 2]);
					f.push_back(static_cast<std::uint8_t>(point));
					f.push_back(static_cast<std::uint8_t>(point >> 8));
				}
				Write32(&f[face + kOffPoints], longer);
				++m_result.harmless;
			}

			Name(face + kOffTexture, false);
			// The engine sets these two for a texture it finds, beside what they speak of (0x42A140). It
			// leaves a face with none as it is, and the draw of one not of a flat colour would take the
			// sequence from the file.
			const std::uint32_t flags = Read32(&f[face + kOffFlags]);
			if (!Read32(&f[face + kOffTexture]) && (flags & (kFlat | kAnimated)) == kAnimated)
			{
				Write32(&f[face + kOffFlags], flags & ~(kAnimated | kTeam));
				++m_result.others;
			}
			return true;
		}

		// Whether each of `count` points is in the file, on no array, and names one of the first `vertices`.
		bool Good(std::uint32_t list, std::int32_t count, std::uint32_t vertices) const
		{
			for (std::int32_t i = 0; i < count; ++i)
			{
				const std::uint64_t at = static_cast<std::uint64_t>(list) + i * 2;
				if (!m_claims.Free(at, 2) || Read16(&f[static_cast<std::size_t>(at)]) >= vertices)
					return false;
			}
			return true;
		}

		void Name(std::uint32_t offsetAt, bool needed)
		{
			const std::uint32_t at = Read32(&f[offsetAt]);
			if (at ? at < m_size : !needed)
				return;
			++m_result.others;
			Write32(&f[offsetAt], m_size);
		}

		Bytes& f;
		const std::uint32_t m_size;                // the file's own; f grows
		ByteClaims m_claims;                       // the pieces and arrays, which the engine changes in place
		std::vector<std::uint32_t> m_nodes;
		Result m_result;
	};

	// Drops what the engine cannot read from a model file's bytes, piece by piece and face by face. A
	// whole file keeps its bytes but for the values Result::harmless counts, each 4 bytes; at least one
	// byte is added after them. A piece keeps its place and its name with nothing to draw in it, since
	// the unit's script finds it by that name.
	inline Result Mend(Bytes& file) { return Mender(file).Run(); }

	// How many rows of its table a polygon takes, at most, in the engine's routines that fill one. They go
	// down its two sides and add a row for every line an edge descends, clipped to the picture, so a
	// side that also climbs takes more rows than the polygon is high. `y`: of the first point.
	inline std::int64_t Rows(const std::int32_t* y, std::size_t stride, std::int32_t points, std::int32_t top, std::int32_t bottom)
	{
		const auto clip = [=](std::int32_t v) { return static_cast<std::int64_t>(v < top ? top : v > bottom ? bottom : v); };
		std::int64_t rows = 0;
		for (std::int32_t i = 0; i < points; ++i)
		{
			const std::int64_t drop = clip(y[(i + 1 < points ? i + 1 : 0) * stride]) - clip(y[i * stride]);
			if (drop > 0)
				rows += drop;
		}
		return rows;
	}
}
