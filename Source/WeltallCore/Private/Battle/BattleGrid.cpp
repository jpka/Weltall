#include "Battle/BattleGrid.h"

#include "Battle/BattleCommand.h"
#include "Battle/BattleContext.h"
#include "Battle/BattlePartyState.h"
#include "Battle/BattleRules.h"

#include <algorithm>
#include <cstdlib>

namespace Weltall
{
	namespace
	{
		constexpr uint8 NoCell = FBattleGrid::NoCell;
		constexpr uint8 Billy = 4;
		constexpr uint8 PartyColumn = 0;
		constexpr uint8 EnemyColumn = 2;

		/** Where the members sharing a square stand within it: across the rows (thirds of a row's step), along the columns (quarters of a column's). */
		struct FStand
		{
			int8 Across = 0;
			int8 Along = 0;
		};

		constexpr std::array<FStand, FBattleContext::SlotCount> Stands{{
			{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}, {2, 0}, {-2, 0},
		}};

		uint8 Cell(uint8 Column, uint8 Row)
		{
			return static_cast<uint8>(Column * BattleGrid::Size + Row);
		}

		bool OnGrid(const FBattleContext& Context, uint8 Slot)
		{
			return Context.Grid.bActive && Slot < FBattleContext::SlotCount && Context.Grid.Cells[Slot] != NoCell;
		}

		bool IsParty(uint8 Slot)
		{
			return Slot < FBattleContext::PartySlotCount;
		}

		/** The farther of the column and row distances: 1 or less is in reach. */
		uint8 Reach(uint8 From, uint8 To)
		{
			const int32 Columns = std::abs(From / BattleGrid::Size - To / BattleGrid::Size);
			const int32 Rows = std::abs(From % BattleGrid::Size - To % BattleGrid::Size);
			return static_cast<uint8>(std::max(Columns, Rows));
		}

		uint16 Clamped(int64 Value)
		{
			return static_cast<uint16>(std::clamp<int64>(Value, 0, 0xFFFF));
		}

		FBattleStagePoint StandPoint(const FBattleGrid& Grid, uint8 Square, uint8 Stand)
		{
			const int64 Column = Square / BattleGrid::Size;
			const int64 Row = static_cast<int64>(Square % BattleGrid::Size) - 1;
			const FStand& Offset = Stands[std::min<std::size_t>(Stand, Stands.size() - 1)];
			const int64 X = Grid.OriginX + Grid.ColumnX * Column + Grid.RowX * Row + Grid.RowX * Offset.Across / 3 + Grid.ColumnX * Offset.Along / 4;
			const int64 Z = Grid.OriginZ + Grid.ColumnZ * Column + Grid.RowZ * Row + Grid.RowZ * Offset.Across / 3 + Grid.ColumnZ * Offset.Along / 4;
			return {Clamped(X), Clamped(Z)};
		}

		/** The first stand in Square no other slot takes. */
		uint8 FreeStand(const FBattleGrid& Grid, uint8 Slot, uint8 Square)
		{
			for (uint8 Stand = 0; Stand < Stands.size(); ++Stand)
			{
				bool bTaken = false;
				for (uint8 Other = 0; Other < FBattleContext::SlotCount; ++Other)
				{
					if (Other != Slot && Grid.Cells[Other] == Square && Grid.Stack[Other] == Stand)
					{
						bTaken = true;
						break;
					}
				}
				if (!bTaken)
				{
					return Stand;
				}
			}
			return static_cast<uint8>(Stands.size() - 1);
		}

		void Place(FBattleContext& Context, uint8 Slot, uint8 Square)
		{
			FBattleGrid& Grid = Context.Grid;
			Grid.Stack[Slot] = FreeStand(Grid, Slot, Square);
			Grid.Cells[Slot] = Square;
			Context.Slots[Slot].Position = StandPoint(Grid, Square, Grid.Stack[Slot]);
		}

		/** One side's slots spread over the rows of Column, in the order they stand across the rows' way. */
		void PlaceSide(FBattleContext& Context, uint8 First, uint8 Last, uint8 Column)
		{
			FBattleGrid& Grid = Context.Grid;
			std::array<std::pair<int64, uint8>, FBattleContext::SlotCount> Order{};
			std::size_t Count = 0;
			for (uint8 Slot = First; Slot < Last; ++Slot)
			{
				if (!Context.InBattle[Slot])
				{
					continue;
				}
				const FBattleStagePoint& At = Context.Slots[Slot].Position;
				const int64 Across = (static_cast<int64>(At.X) - Grid.OriginX) * Grid.RowX + (static_cast<int64>(At.Z) - Grid.OriginZ) * Grid.RowZ;
				Order[Count++] = {Across, Slot};
			}
			std::stable_sort(Order.begin(), Order.begin() + static_cast<std::ptrdiff_t>(Count));
			for (std::size_t Rank = 0; Rank < Count; ++Rank)
			{
				const uint8 Row = static_cast<uint8>((2 * Rank + 1) * BattleGrid::Size / (2 * Count));
				const uint8 Slot = Order[Rank].second;
				Grid.HomeColumn[Slot] = Column;
				Place(Context, Slot, Cell(Column, Row));
			}
		}

		/** The square beside From that brings it nearest To (the reach first, then the steps); NoCell when none is nearer. */
		uint8 StepToward(uint8 From, uint8 To)
		{
			uint8 Best = NoCell;
			uint8 BestReach = Reach(From, To);
			uint8 BestSteps = BattleGridSteps(From, To);
			const int32 Column = From / BattleGrid::Size;
			const int32 Row = From % BattleGrid::Size;
			constexpr std::array<std::pair<int32, int32>, 4> Ways{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
			for (const auto& [DColumn, DRow] : Ways)
			{
				const int32 NextColumn = Column + DColumn;
				const int32 NextRow = Row + DRow;
				if (NextColumn < 0 || NextColumn >= BattleGrid::Size || NextRow < 0 || NextRow >= BattleGrid::Size)
				{
					continue;
				}
				const uint8 Next = Cell(static_cast<uint8>(NextColumn), static_cast<uint8>(NextRow));
				const uint8 NextReach = Reach(Next, To);
				const uint8 NextSteps = BattleGridSteps(Next, To);
				if (NextReach < BestReach || (NextReach == BestReach && NextSteps < BestSteps))
				{
					Best = Next;
					BestReach = NextReach;
					BestSteps = NextSteps;
				}
			}
			return Best;
		}
	}

	void InitBattleGrid(FBattleContext& Context)
	{
		FBattleGrid& Grid = Context.Grid;
		Grid = FBattleGrid{};
		int64 PartyX = 0;
		int64 PartyZ = 0;
		int64 EnemyX = 0;
		int64 EnemyZ = 0;
		int64 Party = 0;
		int64 Enemies = 0;
		for (uint8 Slot = 0; Slot < FBattleContext::SlotCount; ++Slot)
		{
			if (!Context.InBattle[Slot])
			{
				continue;
			}
			const FBattleStagePoint& At = Context.Slots[Slot].Position;
			if (IsParty(Slot))
			{
				PartyX += At.X;
				PartyZ += At.Z;
				++Party;
			}
			else
			{
				EnemyX += At.X;
				EnemyZ += At.Z;
				++Enemies;
			}
		}
		if (Party == 0 || Enemies == 0)
		{
			return;
		}
		PartyX /= Party;
		PartyZ /= Party;
		EnemyX /= Enemies;
		EnemyZ /= Enemies;
		// Column 2 is where the enemies stand on average, column 0 where the party does; the rows as far apart as the columns.
		Grid.ColumnX = static_cast<int32>((EnemyX - PartyX) / 2);
		Grid.ColumnZ = static_cast<int32>((EnemyZ - PartyZ) / 2);
		if (Grid.ColumnX == 0 && Grid.ColumnZ == 0)
		{
			return;
		}
		Grid.bActive = true;
		Grid.OriginX = static_cast<int32>(PartyX);
		Grid.OriginZ = static_cast<int32>(PartyZ);
		Grid.RowX = -Grid.ColumnZ;
		Grid.RowZ = Grid.ColumnX;
		PlaceSide(Context, 0, FBattleContext::PartySlotCount, PartyColumn);
		PlaceSide(Context, FBattleContext::PartySlotCount, FBattleContext::SlotCount, EnemyColumn);
	}

	uint8 BattleGridColumn(const FBattleContext& Context, uint8 Slot)
	{
		return OnGrid(Context, Slot) ? static_cast<uint8>(Context.Grid.Cells[Slot] / BattleGrid::Size) : NoCell;
	}

	uint8 BattleGridRow(const FBattleContext& Context, uint8 Slot)
	{
		return OnGrid(Context, Slot) ? static_cast<uint8>(Context.Grid.Cells[Slot] % BattleGrid::Size) : NoCell;
	}

	uint8 BattleGridSteps(uint8 From, uint8 To)
	{
		const int32 Columns = std::abs(From / BattleGrid::Size - To / BattleGrid::Size);
		const int32 Rows = std::abs(From % BattleGrid::Size - To % BattleGrid::Size);
		return static_cast<uint8>(Columns + Rows);
	}

	bool IsInBattleGridReach(const FBattleContext& Context, uint8 Actor, uint8 Target)
	{
		if (!OnGrid(Context, Actor) || !OnGrid(Context, Target))
		{
			return true;
		}
		return Reach(Context.Grid.Cells[Actor], Context.Grid.Cells[Target]) <= 1;
	}

	bool BattleGridNeedsReach(FBattleContext& Context, uint8 Actor, uint8 Command, uint16 Targets)
	{
		if (!OnGrid(Context, Actor) || Targets == 0 || (Targets & (Targets - 1)) != 0)
		{
			return false;
		}
		uint8 Target = 0;
		while (((Targets >> Target) & 1) == 0)
		{
			++Target;
		}
		if (Target >= FBattleContext::SlotCount || IsParty(Target) == IsParty(Actor))
		{
			return false;
		}
		if (IsParty(Actor) && Context.PartyCharacters[Actor] == Billy)
		{
			return false;
		}
		int32 Index = 0;
		if (!IsParty(Actor))
		{
			Index = FBattleContext::EnemyCommandIndex(Command);
		}
		else if (BattleRules::InGear(Context, Actor))
		{
			Index = FBattleContext::GearCommandIndex(Actor, Command);
		}
		else
		{
			Index = FBattleContext::PartyCommandIndex(Actor, Command);
		}
		if (!FBattleContext::IsLoadedCommand(Index))
		{
			return false;
		}
		return (Context.Commands[static_cast<std::size_t>(Index)].Flags & BattleCommandFlags::Ether) == 0;
	}

	bool BattlePartyAttackNeedsReach(const FBattleContext& Context, uint8 Slot)
	{
		return OnGrid(Context, Slot) && IsParty(Slot) && Context.PartyCharacters[Slot] != Billy;
	}

	uint8 BattleGridNeighbour(const FBattleContext& Context, uint8 Slot, uint8 Direction)
	{
		if (!OnGrid(Context, Slot))
		{
			return NoCell;
		}
		int32 Column = Context.Grid.Cells[Slot] / BattleGrid::Size;
		int32 Row = Context.Grid.Cells[Slot] % BattleGrid::Size;
		switch (Direction)
		{
		case BattleMenuEvents::Right: ++Row; break;
		case BattleMenuEvents::Down: --Column; break;
		case BattleMenuEvents::Left: --Row; break;
		case BattleMenuEvents::Up: ++Column; break;
		default: return NoCell;
		}
		if (Column < 0 || Column >= BattleGrid::Size || Row < 0 || Row >= BattleGrid::Size)
		{
			return NoCell;
		}
		return Cell(static_cast<uint8>(Column), static_cast<uint8>(Row));
	}

	void MoveOnBattleGrid(FBattleContext& Context, uint8 Slot, uint8 Square)
	{
		if (!OnGrid(Context, Slot) || Square >= BattleGrid::Size * BattleGrid::Size)
		{
			return;
		}
		Place(Context, Slot, Square);
	}

	void SettleOnBattleGrid(FBattleContext& Context, uint8 Slot)
	{
		if (OnGrid(Context, Slot))
		{
			Context.Slots[Slot].Position = StandPoint(Context.Grid, Context.Grid.Cells[Slot], Context.Grid.Stack[Slot]);
		}
	}

	uint16 BattleGridStepCost(FBattleContext& Context, uint8 Slot)
	{
		if (!BattleRules::InGear(Context, Slot))
		{
			return 1;
		}
		return std::max<uint16>(Context.GearTurn.Costs[0], 1);
	}

	bool CanPayBattleGridStep(FBattleContext& Context, uint8 Slot)
	{
		if (!IsParty(Slot))
		{
			return false;
		}
		const uint16 Cost = BattleGridStepCost(Context, Slot);
		if (BattleRules::InGear(Context, Slot))
		{
			return Context.Combatants[Slot].GearPart.Fuel >= Cost;
		}
		return Context.Party.ApLeft >= Cost;
	}

	void PayBattleGridStep(FBattleContext& Context, uint8 Slot)
	{
		const uint16 Cost = BattleGridStepCost(Context, Slot);
		if (BattleRules::InGear(Context, Slot))
		{
			FBattleGearPart& Gear = Context.Combatants[Slot].GearPart;
			Gear.Fuel = static_cast<uint16>(Gear.Fuel - std::min(Gear.Fuel, Cost));
			Context.ChangedSlots[Slot] = 1;
			Context.PanelRefresh[Slot] = 1;
			return;
		}
		Context.Party.ApLeft = static_cast<uint8>(Context.Party.ApLeft - std::min<uint16>(Context.Party.ApLeft, Cost));
	}

	void BeginBattleGridEnemyActions(FBattleContext& Context, uint8 Enemy)
	{
		if (Enemy < FBattleContext::SlotCount)
		{
			Context.Grid.StepsLeft[Enemy] = BattleGrid::EnemySteps;
			Context.Grid.Acted[Enemy] = false;
		}
	}

	bool CloseInOnBattleGrid(FBattleContext& Context, uint8 Enemy, uint8 Target)
	{
		if (!OnGrid(Context, Enemy) || !OnGrid(Context, Target))
		{
			return true;
		}
		FBattleGrid& Grid = Context.Grid;
		while (!IsInBattleGridReach(Context, Enemy, Target) && Grid.StepsLeft[Enemy] > 0)
		{
			const uint8 Next = StepToward(Grid.Cells[Enemy], Grid.Cells[Target]);
			if (Next == NoCell)
			{
				break;
			}
			Place(Context, Enemy, Next);
			--Grid.StepsLeft[Enemy];
		}
		const bool bReached = IsInBattleGridReach(Context, Enemy, Target);
		if (bReached)
		{
			Grid.Acted[Enemy] = true;
		}
		return bReached;
	}

	void BackOffOnBattleGrid(FBattleContext& Context, uint8 Enemy)
	{
		if (!OnGrid(Context, Enemy) || !Context.Grid.Acted[Enemy])
		{
			return;
		}
		FBattleGrid& Grid = Context.Grid;
		while (Grid.StepsLeft[Enemy] > 0)
		{
			const uint8 Column = static_cast<uint8>(Grid.Cells[Enemy] / BattleGrid::Size);
			const uint8 Home = Grid.HomeColumn[Enemy];
			if (Column == Home)
			{
				break;
			}
			const uint8 Next = Cell(static_cast<uint8>(Column < Home ? Column + 1 : Column - 1), static_cast<uint8>(Grid.Cells[Enemy] % BattleGrid::Size));
			Place(Context, Enemy, Next);
			--Grid.StepsLeft[Enemy];
		}
		Grid.Acted[Enemy] = false;
	}
}
