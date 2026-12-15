#include "TOLCutTraceComponent.h"
#include "Net/UnrealNetwork.h"
#include "TOLHand.h"
#include "TOLCenterHint.h"
#include "Algo/Reverse.h"
#include "PhysicsEngine/BodySetup.h"
#include "TOLCutFragment.h"
#include "TOLCutMeshData.h"
#include "TOLCutValuation.h"
#include "TOLTreeActivationSubsystem.h"
#include "TOLTreeLeafSubsystem.h"
#include "TOLWorldSave.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "EngineUtils.h"

#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Components/PrimitiveComponent.h"
#include "Math/RotationMatrix.h"
#include "ProceduralMeshComponent.h"
#include "KismetProceduralMeshLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"
#include "TOLTreeRow.h"
#include "TOLCutSettings.h"
#include "HAL/IConsoleManager.h"
#if WITH_EDITOR
#include "AssetRegistry/IAssetRegistry.h"
#endif

namespace
{
	// Rendering duplicates vertices at material and UV seams; identify shared positions.
	// Rendering can duplicate vertices at UV seams, so connect triangles by position.
	FIntVector WeldKey(const FVector& Position)
	{
		constexpr double PositionsPerUnit = 100.0;
		return FIntVector(
			FMath::RoundToInt(Position.X * PositionsPerUnit),
			FMath::RoundToInt(Position.Y * PositionsPerUnit),
			FMath::RoundToInt(Position.Z * PositionsPerUnit));
	}

	// FGeomTools::FixPolyWinding simplifies nearly collinear cap vertices. Restore
	// their actual side-boundary chain, rather than accepting a gap in valuation.
	bool RestoreCapBoundary(UProceduralMeshComponent* Mesh, int32 CapIndex,
		const FVector& PlanePoint, const FVector& PlaneNormal)
	{
		struct FEdge { FIntVector A,B; int32 Count=0; };
		auto AddEdge=[](TMap<FString,FEdge>& Edges,FIntVector A,FIntVector B)
		{
			if (A==B) return;
			FString X=A.ToString(),Y=B.ToString();
			if (X>Y) { Swap(X,Y); Swap(A,B); }
			FEdge& Edge=Edges.FindOrAdd(X+TEXT("|")+Y);
			Edge.A=A; Edge.B=B; ++Edge.Count;
		};
		TMap<FString,FEdge> BodyEdges;
		TMap<FIntVector,FVector> Positions;
		for (int32 S=0; S<CapIndex; ++S)
		{
			const FProcMeshSection* Section=Mesh->GetProcMeshSection(S);
			if (!Section) continue;
			for (int32 I=0; I+2<Section->ProcIndexBuffer.Num(); I+=3)
				for (int32 C=0; C<3; ++C)
				{
					const FVector A=Section->ProcVertexBuffer[Section->ProcIndexBuffer[I+C]].Position;
					const FVector B=Section->ProcVertexBuffer[Section->ProcIndexBuffer[I+(C+1)%3]].Position;
					if (FMath::Abs(FVector::DotProduct(A-PlanePoint,PlaneNormal))>0.03 ||
						FMath::Abs(FVector::DotProduct(B-PlanePoint,PlaneNormal))>0.03) continue;
					Positions.Add(WeldKey(A),A); Positions.Add(WeldKey(B),B);
					AddEdge(BodyEdges,WeldKey(A),WeldKey(B));
				}
		}
		TMap<FIntVector,TArray<FIntVector>> Neighbors;
		for (const auto& Pair : BodyEdges)
			if (Pair.Value.Count==1)
			{
				Neighbors.FindOrAdd(Pair.Value.A).AddUnique(Pair.Value.B);
				Neighbors.FindOrAdd(Pair.Value.B).AddUnique(Pair.Value.A);
			}
		const FProcMeshSection* Original=Mesh->GetProcMeshSection(CapIndex);
		if (!Original) return false;
		FProcMeshSection Cap=*Original;
		for (int32 Pass=0; Pass<=Positions.Num(); ++Pass)
		{
			TMap<FString,FEdge> CapEdges; TSet<FIntVector> CapVertices;
			for (int32 I=0; I+2<Cap.ProcIndexBuffer.Num(); I+=3)
				for (int32 C=0; C<3; ++C)
				{
					const FIntVector A=WeldKey(Cap.ProcVertexBuffer[Cap.ProcIndexBuffer[I+C]].Position);
					const FIntVector B=WeldKey(Cap.ProcVertexBuffer[Cap.ProcIndexBuffer[I+(C+1)%3]].Position);
					CapVertices.Add(A); AddEdge(CapEdges,A,B);
				}
			bool Repaired=false;
			for (const auto& Pair : CapEdges)
			{
				const FEdge& Edge=Pair.Value;
				if (Edge.Count!=1) continue;
				const TArray<FIntVector>* Starts=Neighbors.Find(Edge.A);
				// Existing cuts can contain welded/T-junction boundaries. Only repair
				// a chord when its exact side chain is unambiguous; otherwise retain
				// the engine cap and let the existing full-solid validation decide.
				if (!Starts || Starts->Num()!=2) continue;
				if (Starts->Contains(Edge.B)) continue;
				TArray<FIntVector> Chain;
				for (const FIntVector& Start : *Starts)
				{
					TArray<FIntVector> Candidate; Candidate.Add(Edge.A);
					FIntVector Previous=Edge.A,Current=Start;
					while (Candidate.Num()<=Neighbors.Num())
					{
						Candidate.Add(Current);
						if (Current==Edge.B) { Chain=MoveTemp(Candidate); break; }
						if (CapVertices.Contains(Current)) break;
						const TArray<FIntVector>* Next=Neighbors.Find(Current);
						if (!Next || Next->Num()!=2) break;
						const FIntVector Following=(*Next)[0]==Previous ? (*Next)[1] : (*Next)[0];
						Previous=Current; Current=Following;
					}
					if (!Chain.IsEmpty()) break;
				}
				if (Chain.Num()<3) continue;
				for (int32 I=0; I+2<Cap.ProcIndexBuffer.Num() && !Repaired; I+=3)
					for (int32 C=0; C<3; ++C)
					{
						const uint32 U=Cap.ProcIndexBuffer[I+C],V=Cap.ProcIndexBuffer[I+(C+1)%3],W=Cap.ProcIndexBuffer[I+(C+2)%3];
						const FIntVector A=WeldKey(Cap.ProcVertexBuffer[U].Position),B=WeldKey(Cap.ProcVertexBuffer[V].Position);
						if (!((A==Edge.A && B==Edge.B) || (A==Edge.B && B==Edge.A))) continue;
						if (A!=Chain[0]) Algo::Reverse(Chain);
						const FProcMeshVertex First=Cap.ProcVertexBuffer[U],Last=Cap.ProcVertexBuffer[V];
						const FVector Direction=Last.Position-First.Position;
						TArray<uint32> Indices; Indices.Add(U);
						for (int32 K=1; K+1<Chain.Num(); ++K)
						{
							FProcMeshVertex Vertex=First; Vertex.Position=Positions[Chain[K]];
							const double T=FMath::Clamp(FVector::DotProduct(Vertex.Position-First.Position,Direction)/Direction.SizeSquared(),0.,1.);
							Vertex.UV0=FMath::Lerp(First.UV0,Last.UV0,T);
							Cap.SectionLocalBox+=Vertex.Position;
							Indices.Add(Cap.ProcVertexBuffer.Add(Vertex));
						}
						Indices.Add(V); Cap.ProcIndexBuffer.RemoveAt(I,3,EAllowShrinking::No);
						for (int32 K=1; K<Indices.Num(); ++K)
						{ Cap.ProcIndexBuffer.Add(Indices[K-1]); Cap.ProcIndexBuffer.Add(Indices[K]); Cap.ProcIndexBuffer.Add(W); }
						Repaired=true; break;
					}
				if (Repaired) break;
			}
			if (!Repaired) { Mesh->SetProcMeshSection(CapIndex,Cap); return true; }
		}
		return false;
	}

	bool GetTriangle(const FProcMeshSection& Section, int32 TriangleIndex,
		FVector& A, FVector& B, FVector& C)
	{
		const int32 FirstIndex = TriangleIndex * 3;
		if (TriangleIndex < 0 || FirstIndex + 2 >= Section.ProcIndexBuffer.Num())
		{
			return false;
		}

		const uint32 IndexA = Section.ProcIndexBuffer[FirstIndex];
		const uint32 IndexB = Section.ProcIndexBuffer[FirstIndex + 1];
		const uint32 IndexC = Section.ProcIndexBuffer[FirstIndex + 2];
		if (IndexA >= static_cast<uint32>(Section.ProcVertexBuffer.Num()) ||
			IndexB >= static_cast<uint32>(Section.ProcVertexBuffer.Num()) ||
			IndexC >= static_cast<uint32>(Section.ProcVertexBuffer.Num()))
		{
			return false;
		}

		A = FVector(Section.ProcVertexBuffer[IndexA].Position);
		B = FVector(Section.ProcVertexBuffer[IndexB].Position);
		C = FVector(Section.ProcVertexBuffer[IndexC].Position);
		return true;
	}

	bool FindHitTriangle(UProceduralMeshComponent* Mesh, int32 FaceIndex,
		const FVector& LocalHitPoint, int32& OutSectionIndex, int32& OutTriangleIndex)
	{
		int32 CollisionFaceStart = 0;
		double BestDistanceSquared = TNumericLimits<double>::Max();
		int32 BestSectionIndex = INDEX_NONE;
		int32 BestTriangleIndex = INDEX_NONE;

		for (int32 SectionIndex = 0; SectionIndex < Mesh->GetNumSections(); ++SectionIndex)
		{
			const FProcMeshSection* Section = Mesh->GetProcMeshSection(SectionIndex);
			if (!Section || !Section->bEnableCollision)
			{
				continue;
			}

			const int32 TriangleCount = Section->ProcIndexBuffer.Num() / 3;
			for (int32 TriangleIndex = 0; TriangleIndex < TriangleCount; ++TriangleIndex)
			{
				FVector A, B, C;
				if (!GetTriangle(*Section, TriangleIndex, A, B, C))
				{
					continue;
				}

				const FVector Closest = FMath::ClosestPointOnTriangleToPoint(LocalHitPoint, A, B, C);
				const double DistanceSquared = FVector::DistSquared(LocalHitPoint, Closest);
				if (DistanceSquared < BestDistanceSquared)
				{
					BestDistanceSquared = DistanceSquared;
					BestSectionIndex = SectionIndex;
					BestTriangleIndex = TriangleIndex;
				}

				// The collision face index disambiguates overlapping segment surfaces at forks.
				if (FaceIndex == CollisionFaceStart + TriangleIndex && DistanceSquared <= 25.0)
				{
					OutSectionIndex = SectionIndex;
					OutTriangleIndex = TriangleIndex;
					return true;
				}
			}
			CollisionFaceStart += TriangleCount;
		}

		// Some trace providers do not supply FaceIndex. Locate the hit surface instead.
		if (BestSectionIndex != INDEX_NONE && BestDistanceSquared <= 25.0)
		{
			OutSectionIndex = BestSectionIndex;
			OutTriangleIndex = BestTriangleIndex;
			return true;
		}
		return false;
	}

	struct FMeshEdge
	{
		FVector A, B;
		TArray<FVector> Normals;
	};

	UTOLCutMeshData* GetCutData(UProceduralMeshComponent* Mesh)
	{
		if (!Mesh || !Mesh->GetOwner()) return nullptr;
		UTOLCutMeshData* Data = Mesh->GetOwner()->FindComponentByClass<UTOLCutMeshData>();
		if (!Data)
		{
			Data = NewObject<UTOLCutMeshData>(Mesh->GetOwner());
			Mesh->GetOwner()->AddInstanceComponent(Data);
			Data->RegisterComponent();
		}
		return Data->EnsureSegments(Mesh) ? Data : nullptr;
	}
	bool FindLocalAxis(UProceduralMeshComponent* Mesh, const FVector& Point,
		const FVector& PreferredDirection, FVector& Axis, int32* OutIndex = nullptr)
	{
		const UTOLCutMeshData* Data=GetCutData(Mesh);
		if (!Data) return false;
		double Best=TNumericLimits<double>::Max();
		for (int32 Index=0; Index<Data->Segments.Num(); ++Index)
		{
			const FTOLCutSegment& Segment=Data->Segments[Index];
			const FVector Candidate=(Segment.End-Segment.Start).GetSafeNormal();
			if (Candidate.IsNearlyZero()) continue;
			const double Distance=FVector::DistSquared(Point,
				FMath::ClosestPointOnSegment(Point,Segment.Start,Segment.End));
			if (Distance < Best) { Best=Distance; Axis=Candidate; if (OutIndex) *OutIndex=Index; }
		}
		if (Best == TNumericLimits<double>::Max()) return false;
		if (FVector::DotProduct(Axis,PreferredDirection)<0.0) Axis=-Axis;
		return true;
	}

	FProcMeshSection CopyTriangles(const FProcMeshSection& Source, const TArray<int32>& Triangles)
	{
		FProcMeshSection Result;
		Result.bEnableCollision = Source.bEnableCollision;
		Result.bSectionVisible = Source.bSectionVisible;
		TMap<int32, int32> VertexMap;
		for (const int32 Triangle : Triangles)
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const int32 SourceIndex = Source.ProcIndexBuffer[Triangle * 3 + Corner];
				int32* DestIndex = VertexMap.Find(SourceIndex);
				if (!DestIndex)
				{
					const int32 NewIndex = Result.ProcVertexBuffer.Add(Source.ProcVertexBuffer[SourceIndex]);
					Result.SectionLocalBox += Source.ProcVertexBuffer[SourceIndex].Position;
					DestIndex = &VertexMap.Add(SourceIndex, NewIndex);
				}
				Result.ProcIndexBuffer.Add(*DestIndex);
			}
		}
		return Result;
	}

	void AppendSection(FProcMeshSection& Dest, const FProcMeshSection& Source)
	{
		const int32 Offset = Dest.ProcVertexBuffer.Num();
		for (const FProcMeshVertex& Vertex : Source.ProcVertexBuffer)
		{
			Dest.ProcVertexBuffer.Add(Vertex);
			Dest.SectionLocalBox += Vertex.Position;
		}
		for (const uint32 Index : Source.ProcIndexBuffer)
		{
			Dest.ProcIndexBuffer.Add(Offset + Index);
		}
	}

	void ConnectedGeometry(UProceduralMeshComponent* Mesh, int32 HitSection, int32 HitTriangle,
		TArray<FProcMeshSection>& Selected, TArray<FProcMeshSection>& Remainder)
	{
		struct FTriangleRef { int32 Section, Triangle; };
		TArray<FTriangleRef> Triangles;
		TMap<FIntVector,TArray<int32>> Adjacency;
		int32 Seed=INDEX_NONE;
		for (int32 S=0; S<Mesh->GetNumSections(); ++S)
		{
			const FProcMeshSection* Section=Mesh->GetProcMeshSection(S);
			if (!Section) continue;
			for (int32 T=0; T<Section->ProcIndexBuffer.Num()/3; ++T)
			{
				FVector A,B,C;
				if (!GetTriangle(*Section,T,A,B,C)) continue;
				const int32 Index=Triangles.Add({S,T});
				if (S==HitSection && T==HitTriangle) Seed=Index;
				for (const FVector& P : {A,B,C}) Adjacency.FindOrAdd(WeldKey(P)).Add(Index);
			}
		}
		TSet<int32> Visited;
		TArray<int32> Queue;
		if (Seed!=INDEX_NONE) { Queue.Add(Seed); Visited.Add(Seed); }
		for (int32 I=0; I<Queue.Num(); ++I)
		{
			const FTriangleRef Ref=Triangles[Queue[I]];
			FVector A,B,C;
			GetTriangle(*Mesh->GetProcMeshSection(Ref.Section),Ref.Triangle,A,B,C);
			for (const FVector& P : {A,B,C})
			{
				for (const int32 N : Adjacency[WeldKey(P)])
				{
					if (!Visited.Contains(N)) { Visited.Add(N); Queue.Add(N); }
				}
			}
		}
		Selected.SetNum(Mesh->GetNumSections()); Remainder.SetNum(Mesh->GetNumSections());
		for (int32 S=0; S<Mesh->GetNumSections(); ++S)
		{
			TArray<int32> Keep,Other;
			for (int32 I=0; I<Triangles.Num(); ++I)
			{
				if (Triangles[I].Section!=S) continue;
				(Visited.Contains(I) ? Keep : Other).Add(Triangles[I].Triangle);
			}
			if (const FProcMeshSection* Section=Mesh->GetProcMeshSection(S))
			{
				Selected[S]=CopyTriangles(*Section,Keep);
				Remainder[S]=CopyTriangles(*Section,Other);
			}
		}
	}

	/** Flood only the surface on the detached side of the plane. Crossing triangles
	 * belonging to that island form the local cut patch; every other original
	 * triangle stays intact, even when the infinite plane intersects another branch. */
	bool SelectBranchCut(UProceduralMeshComponent* Mesh, int32 SegmentIndex,
		const FVector& PlanePoint, const FVector& KeepNormal,
		TArray<FProcMeshSection>& Selected, TArray<FProcMeshSection>& Remainder, FString& OutReason)
	{
		auto Fail=[&](FString Why){ OutReason=MoveTemp(Why); return false; };
		struct FTriangle { int32 Section, Index; TArray<FVector> FarPolygon; };
		TArray<FTriangle> Triangles;
		TMap<FIntVector,TArray<int32>> Adjacency;
		int32 Seed=INDEX_NONE;
		double Best=TNumericLimits<double>::Max();
		for (int32 S=0; S<Selected.Num(); ++S)
		{
			for (int32 T=0; T<Selected[S].ProcIndexBuffer.Num()/3; ++T)
			{
				FVector A,B,C;
				if (!GetTriangle(Selected[S],T,A,B,C)) return Fail(TEXT("invalid triangle"));
				const FVector P[]={A,B,C};
				FTriangle Triangle; Triangle.Section=S; Triangle.Index=T;
				double Furthest=0.0;
				for (int32 E=0; E<3; ++E)
				{
					const FVector X=P[E], Y=P[(E+1)%3];
					const double DX=-FVector::DotProduct(X-PlanePoint,KeepNormal);
					const double DY=-FVector::DotProduct(Y-PlanePoint,KeepNormal);
					Furthest=FMath::Max(Furthest,DX);
					if (DX>=0.0) Triangle.FarPolygon.Add(X);
					if ((DX>0.0 && DY<0.0) || (DX<0.0 && DY>0.0))
						Triangle.FarPolygon.Add(X+(Y-X)*(DX/(DX-DY)));
				}
				if (Furthest<0.0001 || Triangle.FarPolygon.Num()<3) continue;
				double Area=0.0;
				for (int32 I=1; I+1<Triangle.FarPolygon.Num(); ++I)
					Area+=FVector::CrossProduct(Triangle.FarPolygon[I]-Triangle.FarPolygon[0],
						Triangle.FarPolygon[I+1]-Triangle.FarPolygon[0]).SizeSquared();
				if (Area<1.e-12) continue;
				const int32 Index=Triangles.Add(MoveTemp(Triangle));
				const TArray<FVector>& Polygon=Triangles[Index].FarPolygon;
				for (const FVector& V : Polygon) Adjacency.FindOrAdd(WeldKey(V)).AddUnique(Index);
				for (int32 I=1; I+1<Polygon.Num(); ++I)
				{
					const double Distance=FVector::DistSquared(PlanePoint,
						FMath::ClosestPointOnTriangleToPoint(PlanePoint,Polygon[0],Polygon[I],Polygon[I+1]));
					if (Distance<Best) { Best=Distance; Seed=Index; }
				}
			}
		}
		if (Seed==INDEX_NONE || Best>25.0) return Fail(FString::Printf(TEXT("no far-side surface near the plane point (%.2f cm)"),Seed==INDEX_NONE ? -1.0 : FMath::Sqrt(Best)));
		TSet<int32> Visited; Visited.Add(Seed);
		TArray<int32> Queue; Queue.Add(Seed);
		for (int32 I=0; I<Queue.Num(); ++I)
		{
			for (const FVector& V : Triangles[Queue[I]].FarPolygon)
				for (int32 N : Adjacency[WeldKey(V)])
					if (!Visited.Contains(N)) { Visited.Add(N); Queue.Add(N); }
		}
		// Require one closed boundary, entirely owned by the hit segment. A plane
		// through an ambiguous junction must not take a sibling branch or the trunk.
		TMap<FIntVector,TSet<FIntVector>> Boundary;
		for (int32 Index : Queue)
		{
			const FTriangle& Ref=Triangles[Index];
			FVector A,B,C; GetTriangle(Selected[Ref.Section],Ref.Index,A,B,C);
			const FVector P[]={A,B,C}; TArray<FVector> Crossings;
			bool bNear=false, bFar=false;
			for (int32 E=0; E<3; ++E)
			{
				const FVector X=P[E],Y=P[(E+1)%3];
				const double DX=FVector::DotProduct(X-PlanePoint,KeepNormal);
				const double DY=FVector::DotProduct(Y-PlanePoint,KeepNormal);
				bNear|=DX>0.0001; bFar|=DX<-0.0001;
				FVector Q; bool bCross=false;
				if (FMath::Abs(DX)<0.0001) { Q=X; bCross=true; }
				else if (DX*DY<0.0) { Q=X+(Y-X)*(DX/(DX-DY)); bCross=true; }
				if (bCross && !Crossings.ContainsByPredicate([&](const FVector& V){return WeldKey(V)==WeldKey(Q);})) Crossings.Add(Q);
			}
			if (!bNear || !bFar) continue;
			if (Crossings.Num()!=2) return Fail(FString::Printf(TEXT("triangle crosses the plane at %d points"),Crossings.Num()));
			FVector Axis; int32 Owner=INDEX_NONE;
			// A long junction triangle can cross this segment's plane while its
			// centre still belongs to the trunk/sibling. Do not clip that shared face.
			if (!FindLocalAxis(Mesh,(A+B+C)/3.0,KeepNormal,Axis,&Owner) || Owner!=SegmentIndex)
				return Fail(FString::Printf(TEXT("crossing triangle centre belongs to segment %d"),Owner));
			if (!FindLocalAxis(Mesh,(Crossings[0]+Crossings[1])*0.5,KeepNormal,Axis,&Owner) || Owner!=SegmentIndex)
				return Fail(FString::Printf(TEXT("boundary edge belongs to segment %d"),Owner));
			const FIntVector X=WeldKey(Crossings[0]), Y=WeldKey(Crossings[1]);
			if (X==Y) return Fail(TEXT("degenerate boundary edge"));
			Boundary.FindOrAdd(X).Add(Y); Boundary.FindOrAdd(Y).Add(X);
		}
		if (Boundary.Num()<3) return Fail(FString::Printf(TEXT("boundary has only %d points"),Boundary.Num()));
		TArray<FIntVector> Loop; TSet<FIntVector> Seen;
		for (const auto& Entry : Boundary)
		{
			if (Entry.Value.Num()!=2) return Fail(FString::Printf(TEXT("boundary point with %d neighbours (open or branching loop)"),Entry.Value.Num()));
			if (Loop.IsEmpty()) { Loop.Add(Entry.Key); Seen.Add(Entry.Key); }
		}
		for (int32 I=0; I<Loop.Num(); ++I)
			for (const FIntVector& N : Boundary[Loop[I]])
				if (!Seen.Contains(N)) { Seen.Add(N); Loop.Add(N); }
		if (Seen.Num()!=Boundary.Num()) return Fail(FString::Printf(TEXT("boundary splits into several loops (%d of %d points in the first)"),Seen.Num(),Boundary.Num()));
		TArray<TSet<int32>> Patch; Patch.SetNum(Selected.Num());
		for (int32 I : Queue) Patch[Triangles[I].Section].Add(Triangles[I].Index);
		for (int32 S=0; S<Selected.Num(); ++S)
		{
			TArray<int32> Keep,Other;
			for (int32 T=0; T<Selected[S].ProcIndexBuffer.Num()/3; ++T)
				(Patch[S].Contains(T) ? Keep : Other).Add(T);
			AppendSection(Remainder[S],CopyTriangles(Selected[S],Other));
			Selected[S]=CopyTriangles(Selected[S],Keep);
		}
		return true;
	}

	double DistanceToGeometry(const TArray<FProcMeshSection>& Geometry, const FVector& Point)
	{
		double Best=TNumericLimits<double>::Max();
		for (const FProcMeshSection& Section : Geometry)
			for (int32 T=0; T<Section.ProcIndexBuffer.Num()/3; ++T)
			{
				FVector A,B,C;
				if (GetTriangle(Section,T,A,B,C)) Best=FMath::Min(Best,
					FVector::DistSquared(Point,FMath::ClosestPointOnTriangleToPoint(Point,A,B,C)));
			}
		return Best;
	}

	void RebuildConvexCollision(UProceduralMeshComponent* Mesh)
	{
		// ProceduralMeshComponent disables this cook by default. Reflected pieces
		// require it just as much as non-mirrored pieces require their normal cook.
		if (Mesh->GetComponentTransform().GetDeterminant()<0)
			if (UBodySetup* Body=Mesh->GetBodySetup()) Body->bGenerateMirroredCollision=true;
		Mesh->ClearCollisionConvexMeshes();
		const UTOLCutMeshData* Data=GetCutData(Mesh);
		if (!Data) return;
		TArray<TArray<FVector>> Hulls; Hulls.SetNum(Data->Segments.Num());
		TArray<TSet<FIntVector>> Seen; Seen.SetNum(Data->Segments.Num());
		for (int32 S=0; S<Mesh->GetNumSections(); ++S)
		{
			const FProcMeshSection* Section=Mesh->GetProcMeshSection(S);
			if (!Section) continue;
			for (int32 T=0; T<Section->ProcIndexBuffer.Num()/3; ++T)
			{
				FVector A,B,C;
				if (!GetTriangle(*Section,T,A,B,C)) continue;
				const FVector Center=(A+B+C)/3.0;
				int32 BestIndex=INDEX_NONE; double Best=TNumericLimits<double>::Max();
				for (int32 I=0; I<Data->Segments.Num(); ++I)
				{
					const FTOLCutSegment& Segment=Data->Segments[I];
					const double Distance=FVector::DistSquared(Center,FMath::ClosestPointOnSegment(Center,Segment.Start,Segment.End));
					if (Distance<Best) { Best=Distance; BestIndex=I; }
				}
				if (BestIndex==INDEX_NONE) continue;
				for (const FVector& P : {A,B,C})
				{
					if (!Seen[BestIndex].Contains(WeldKey(P)))
					{ Seen[BestIndex].Add(WeldKey(P)); Hulls[BestIndex].Add(P); }
				}
			}
		}
		for (TArray<FVector>& Hull : Hulls)
			if (Hull.Num()>=4) Mesh->AddCollisionConvexMesh(MoveTemp(Hull));
	}

	bool ReadRowNumber(const FDataTableRowHandle& Handle, const FString& Name, double& Out)
	{
		if (!Handle.DataTable || Handle.RowName.IsNone()) return false;
		const uint8* const* Row=Handle.DataTable->GetRowMap().Find(Handle.RowName);
		if (!Row) return false;
		for (TFieldIterator<FProperty> It(Handle.DataTable->GetRowStruct()); It; ++It)
		{
			FString Key=It->GetAuthoredName().ToLower().Replace(TEXT(" "),TEXT(""));
			if (Key!=Name) continue;
			const FNumericProperty* Number=CastField<FNumericProperty>(*It);
			if (!Number) return false;
			const void* Value=Number->ContainerPtrToValuePtr<void>(*Row);
			Out=Number->IsFloatingPoint() ? Number->GetFloatingPointPropertyValue(Value) :
				static_cast<double>(Number->GetSignedIntPropertyValue(Value));
			return FMath::IsFinite(Out);
		}
		return false;
	}

	/** An object column (hard or soft reference) of a row, e.g. DT_Axe "Mesh" / "Material". */
	UObject* ReadRowObject(const FDataTableRowHandle& Handle, const FString& Name)
	{
		if (!Handle.DataTable || Handle.RowName.IsNone()) return nullptr;
		const uint8* const* Row=Handle.DataTable->GetRowMap().Find(Handle.RowName);
		if (!Row) return nullptr;
		for (TFieldIterator<FProperty> It(Handle.DataTable->GetRowStruct()); It; ++It)
		{
			if (It->GetAuthoredName().ToLower().Replace(TEXT(" "),TEXT(""))!=Name) continue;
			const void* Value=It->ContainerPtrToValuePtr<void>(*Row);
			if (const FSoftObjectProperty* Soft=CastField<FSoftObjectProperty>(*It)) return Soft->GetPropertyValue(Value).LoadSynchronous();
			if (const FObjectPropertyBase* Object=CastField<FObjectPropertyBase>(*It)) return Object->GetObjectPropertyValue(Value);
			return nullptr;
		}
		return nullptr;
	}

	// BPC_PlayerStats is a Blueprint component; its variables are read and written by name.
	const FName MoneyStatName(TEXT("Money Current"));

	UActorComponent* FindPlayerStats(const AActor* Owner)
	{
		if (!Owner) return nullptr;
		for (UActorComponent* Component : Owner->GetComponents())
			if (Component && CastField<FNumericProperty>(Component->GetClass()->FindPropertyByName(MoneyStatName))) return Component;
		return nullptr;
	}

	bool ReadStatValue(const UObject* Object, FName Name, double& Out)
	{
		const FNumericProperty* Property=Object ? CastField<FNumericProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
		if (!Property) return false;
		const void* Value=Property->ContainerPtrToValuePtr<void>(Object);
		Out=Property->IsFloatingPoint() ? Property->GetFloatingPointPropertyValue(Value) : double(Property->GetSignedIntPropertyValue(Value));
		return FMath::IsFinite(Out);
	}

	void WriteStatValue(UObject* Object, FName Name, double Value)
	{
		const FNumericProperty* Property=Object ? CastField<FNumericProperty>(Object->GetClass()->FindPropertyByName(Name)) : nullptr;
		if (!Property) return;
		void* Target=Property->ContainerPtrToValuePtr<void>(Object);
		if (Property->IsFloatingPoint()) Property->SetFloatingPointPropertyValue(Target,Value);
		else Property->SetIntPropertyValue(Target,int64(FMath::RoundToInt64(Value)));
	}

	// A non-zero profile price wins; otherwise the optional DT_Tree column "Price Per M3"
	// (coins per cubic metre, Float or Integer) prices the tree. Returns 0 when neither is set.
	int64 ResolveUnitPriceMinor(const FTOLDormantTreeProfile& Profile)
	{
		if (Profile.UnitPricePerM3Minor>0) return Profile.UnitPricePerM3Minor;
		double Coins=0;
		if (!ReadRowNumber(Profile.TreeData,TEXT("priceperm3"),Coins) || Coins<=0) return 0;
		const double Minor=FMath::RoundToDouble(Coins*100.0);
		if (Minor>double(TOLCutValuation::MaxMoney))
		{
			UE_LOG(LogTemp, Warning, TEXT("Cutting: DT_Tree row %s Price Per M3 is too large; tree left unpriced."),
				*Profile.TreeData.RowName.ToString());
			return 0;
		}
		return static_cast<int64>(Minor);
	}

	// Chaos derives mass from convex volume with the default material's 0.75 mass power,
	// which makes a felled trunk ~10x lighter than wood. Pieces use real volume x density.
	constexpr double DefaultWoodDensityKgM3=700.0;
	void ApplyPhysicalMass(UProceduralMeshComponent* Mesh, const UTOLCutMeshData* Data)
	{
		if (!Mesh || !Data) return;
		double Density=DefaultWoodDensityKgM3;
		double RowDensity=0;
		// Optional DT_Tree column "Density Kg M3" overrides the default per tree type.
		if (ReadRowNumber(Data->TreeData,TEXT("densitykgm3"),RowDensity) && RowDensity>0) Density=RowDensity;
		double VolumeM3=0; FString Error;
		if (!UTOLCutMeshData::MeasureMeshVolume(Mesh,VolumeM3,Error) || !(VolumeM3>0))
		{
			UE_LOG(LogTemp, Warning, TEXT("Cutting: physical mass not applied to %s: %s"),*GetNameSafe(Mesh->GetOwner()),*Error);
			return;
		}
		const float MassKg=static_cast<float>(FMath::Clamp(VolumeM3*Density,0.1,1.0e7));
		Mesh->SetMassOverrideInKg(NAME_None,MassKg,true);
	}

	bool HasCutClearance(UProceduralMeshComponent* Mesh, int32 SegmentIndex,
		const FVector& PlanePoint, const FVector& Axis, double MinimumLength)
	{
		const FTransform Transform=Mesh->GetComponentTransform();
		const FVector WorldAxis=Transform.TransformVector(Axis).GetSafeNormal();
		double Min=TNumericLimits<double>::Max(), Max=TNumericLimits<double>::Lowest();
		for (int32 S=0; S<Mesh->GetNumSections(); ++S)
		{
			const FProcMeshSection* Section=Mesh->GetProcMeshSection(S);
			if (!Section) continue;
			for (int32 T=0; T<Section->ProcIndexBuffer.Num()/3; ++T)
			{
				FVector A,B,C,Detected; int32 Index=INDEX_NONE;
				if (!GetTriangle(*Section,T,A,B,C) || !FindLocalAxis(Mesh,(A+B+C)/3.0,Axis,Detected,&Index) || Index!=SegmentIndex) continue;
				for (const FVector& P : {A,B,C})
				{
					const double Along=FVector::DotProduct(Transform.TransformPosition(P)-Transform.TransformPosition(PlanePoint),WorldAxis);
					Min=FMath::Min(Min,Along); Max=FMath::Max(Max,Along);
				}
			}
		}
		return Min < -FMath::Max(MinimumLength,0.01) && Max > FMath::Max(MinimumLength,0.01);
	}

	struct FBranchCutPlan
	{
		TArray<FProcMeshSection> Selected, Remainder;
		FVector PlaneWorld=FVector::ZeroVector, PlaneLocal=FVector::ZeroVector;
		FVector KeepNormal=FVector::ZeroVector, KeepLocal=FVector::ZeroVector;
		int32 SectionIndex=INDEX_NONE, HitSegment=INDEX_NONE;
		double Shift=0.0;
	};

	/** Plans a cut through PlanePoint with normal PlaneNormal. If that exact plane has no single closed
	 * boundary on the hit segment (typically right at a fork, where it would also catch the trunk or a
	 * sibling branch), and bAllowShift is set, the nearest valid plane along the normal is used instead:
	 * a few cm further along the branch the boundary is unambiguous. Without this a chop near a fork filled
	 * up to 100% and then every further hit was rejected, so the tree could never be cut there. */
	bool PlanBranchCut(UProceduralMeshComponent* Mesh, const FHitResult& Hit, const FVector& LocalHitPoint,
		const FVector& PlanePoint, const FVector& PlaneNormal, const FVector& TrunkAxisLocal,
		double MinimumPieceLength, bool bAllowShift, FBranchCutPlan& Out, FString& OutReason)
	{
		int32 TriangleIndex=INDEX_NONE;
		if (!Mesh || !FindHitTriangle(Mesh,Hit.FaceIndex,LocalHitPoint,Out.SectionIndex,TriangleIndex))
		{ OutReason=TEXT("hit triangle not found"); return false; }
		UTOLCutMeshData* Data=GetCutData(Mesh);
		FVector SegmentAxis;
		if (!Data || Data->Segments.IsEmpty() || !FindLocalAxis(Mesh,LocalHitPoint,TrunkAxisLocal.GetSafeNormal(),SegmentAxis,&Out.HitSegment))
		{ OutReason=TEXT("no tree segment at the hit"); return false; }
		TArray<FProcMeshSection> Selected0, Remainder0;
		ConnectedGeometry(Mesh,Out.SectionIndex,TriangleIndex,Selected0,Remainder0);
		// Keep the root side. Centerline endpoints survive cuts and give a stable
		// reference even when a branch is shorter than its cross-section.
		FVector Root=Data->Segments[0].Start;
		const FVector RootAxis=Data->GetTrunkAxis(TrunkAxisLocal);
		for (const FTOLCutSegment& Segment : Data->Segments)
			for (const FVector& P : {Segment.Start,Segment.End})
				if (FVector::DotProduct(P,RootAxis)<FVector::DotProduct(Root,RootAxis)) Root=P;
		const FTransform Transform=Mesh->GetComponentTransform();
		const FVector RootWorld=Transform.TransformPosition(Root);
		const FVector Normal=PlaneNormal.GetSafeNormal();
		if (Normal.IsNearlyZero()) { OutReason=TEXT("invalid plane normal"); return false; }
		FString ShiftReason; double ShiftReasonAt=0.0; bool bTooCloseToEnd=false;
		auto Try=[&](double Shift)->bool
		{
			FVector Local=Transform.InverseTransformPosition(PlanePoint+Normal*Shift);
			if (Shift!=0.0)
			{
				// Moving along the axis leaves the bark of a tapering branch; the plane point must stay on
				// the hit island's surface for SelectBranchCut to find the cut patch.
				double Best=TNumericLimits<double>::Max(); FVector Snapped=Local;
				for (const FProcMeshSection& Section : Selected0)
					for (int32 T=0; T<Section.ProcIndexBuffer.Num()/3; ++T)
					{
						FVector A,B,C;
						if (!GetTriangle(Section,T,A,B,C)) continue;
						const FVector Q=FMath::ClosestPointOnTriangleToPoint(Local,A,B,C);
						const double D=FVector::DistSquared(Q,Local);
						if (D<Best) { Best=D; Snapped=Q; }
					}
				Local=Snapped;
			}
			const FVector World=Transform.TransformPosition(Local);
			auto Reject=[&](const FString& Why)
			{
				if (Shift==0.0) OutReason=Why;
				else if (ShiftReason.IsEmpty()) { ShiftReason=Why; ShiftReasonAt=Shift; }
				return false;
			};
			if (!HasCutClearance(Mesh,Out.HitSegment,Local,SegmentAxis,MinimumPieceLength))
			{
				if (Shift==0.0) bTooCloseToEnd=true;
				return Reject(TEXT("too close to the end of the piece"));
			}
			const FVector Keep=FVector::DotProduct(RootWorld-World,Normal)>=0.0 ? Normal : -Normal;
			const FVector KeepLocal=(Transform.GetScale3D()*Transform.InverseTransformVectorNoScale(Keep)).GetSafeNormal();
			TArray<FProcMeshSection> Selected=Selected0, Remainder=Remainder0;
			FString Reason;
			if (!SelectBranchCut(Mesh,Out.HitSegment,Local,KeepLocal,Selected,Remainder,Reason)) return Reject(Reason);
			Out.Selected=MoveTemp(Selected); Out.Remainder=MoveTemp(Remainder);
			Out.PlaneWorld=World; Out.PlaneLocal=Local; Out.KeepNormal=Keep; Out.KeepLocal=KeepLocal;
			Out.Shift=FVector::DotProduct(World-PlanePoint,Normal);
			if (Shift!=0.0 && FMath::IsNearlyZero(Out.Shift,0.01)) Out.Shift=Shift;
			return true;
		};
		if (Try(0.0)) return true;
		if (!bAllowShift) return false;
		// Shifting is for forks only. A hit next to a real end of the piece, typically the cap of the cut
		// just completed while the player keeps clicking the same spot, must stay rejected; moving it would
		// slice off a thin disc per extra click. Per-segment clearance also fails right at a fork (the
		// branch's own triangles start a bit further out), so tell them apart by the cut caps: every cut
		// stores its cap as its own, perfectly flat mesh section (bark sections never are), so a flat
		// section across this branch within the minimum piece length means the hit is next to a cut end.
		if (bTooCloseToEnd)
		{
			const FVector LineA=Transform.TransformPosition(Data->Segments[Out.HitSegment].Start);
			const FVector LineB=Transform.TransformPosition(Data->Segments[Out.HitSegment].End);
			const double HitRadius=FVector::Dist(PlanePoint,FMath::ClosestPointOnInfiniteLine(LineA,LineB,PlanePoint));
			const double Reach=FMath::Max(MinimumPieceLength,0.01)+1.0;
			for (const FProcMeshSection& Section : Selected0)
			{
				if (Section.ProcIndexBuffer.Num()<3 || Section.ProcVertexBuffer.IsEmpty()) continue;
				FVector A,B,C,FaceNormal=FVector::ZeroVector;
				for (int32 T=0; T<Section.ProcIndexBuffer.Num()/3 && FaceNormal.IsNearlyZero(); ++T)
					if (GetTriangle(Section,T,A,B,C))
						FaceNormal=FVector::CrossProduct(Transform.TransformPosition(B)-Transform.TransformPosition(A),
							Transform.TransformPosition(C)-Transform.TransformPosition(A)).GetSafeNormal();
				if (FaceNormal.IsNearlyZero() || FMath::Abs(FVector::DotProduct(FaceNormal,Normal))<0.95) continue;
				const FVector Origin=Transform.TransformPosition(A);
				bool bFlat=true, bNearHit=false;
				for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
				{
					const FVector P=Transform.TransformPosition(FVector(Vertex.Position));
					if (FMath::Abs(FVector::DotProduct(P-Origin,FaceNormal))>0.5) { bFlat=false; break; }
					bNearHit|=FMath::Abs(FVector::DotProduct(P-PlanePoint,Normal))<=Reach &&
						FVector::Dist(P,FMath::ClosestPointOnInfiniteLine(LineA,LineB,P))<=HitRadius*1.5+1.0;
				}
				if (bFlat && bNearHit) return false;
			}
		}
		const FTOLCutSegment& Segment=Data->Segments[Out.HitSegment];
		const double Length=FVector::Dist(Transform.TransformPosition(Segment.Start),Transform.TransformPosition(Segment.End));
		const double MaxShift=FMath::Max(Length*0.5,2.0), Step=FMath::Clamp(Length/40.0,0.5,5.0);
		for (double Distance=Step; Distance<=MaxShift+KINDA_SMALL_NUMBER; Distance+=Step)
			if (Try(Distance) || Try(-Distance)) return true;
		if (!ShiftReason.IsEmpty())
			OutReason+=FString::Printf(TEXT("; moved %.1f cm: %s"),ShiftReasonAt,*ShiftReason);
		return false;
	}

	void RefreshCutMarks(UProceduralMeshComponent* Mesh, UTOLCutMeshData* Data, UMaterialInterface* Material)
	{
		if (!Data->CutMarks && !Data->ActiveCuts.IsEmpty() && Material)
		{
			Data->CutMarks=NewObject<UProceduralMeshComponent>(Mesh->GetOwner());
			Mesh->GetOwner()->AddInstanceComponent(Data->CutMarks);
			Data->CutMarks->SetMobility(EComponentMobility::Movable);
			Data->CutMarks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Data->CutMarks->RegisterComponent();
			Data->CutMarks->AttachToComponent(Mesh,FAttachmentTransformRules::SnapToTargetIncludingScale);
			Data->CutMarks->SetRelativeTransform(FTransform::Identity);
			UMaterialInstanceDynamic* Black=UMaterialInstanceDynamic::Create(Material,Data->CutMarks);
			Black->SetVectorParameterValue(TEXT("Color"),FLinearColor::Black);
			Data->CutMarks->SetMaterial(0,Black);
		}
		if (!Data->CutMarks) return;
		Data->CutMarks->ClearAllMeshSections();
		TArray<FVector> Vertices,Normals;
		TArray<int32> Indices;
		TArray<FVector2D> UV;
		TArray<FLinearColor> Colors;
		TArray<FProcMeshTangent> Tangents;
		const FTransform Transform=Mesh->GetComponentTransform();
		for (const FTOLActiveCut& Cut : Data->ActiveCuts)
		{
			const FVector WorldAxis=Transform.TransformVector(Cut.AxisLocal).GetSafeNormal();
			const FVector Normal=(Transform.GetScale3D()*Transform.InverseTransformVectorNoScale(WorldAxis)).GetSafeNormal();
			const double Scale=FMath::Max(Transform.TransformVector(Cut.AxisLocal).Size(),0.001);
			const FVector HalfWidth=Cut.AxisLocal*(0.15+0.85*FMath::Clamp(Cut.Progress/Cut.RequiredProgress,0.0,1.0))/Scale;
			for (int32 S=0; S<Mesh->GetNumSections(); ++S)
			{
				const FProcMeshSection* Section=Mesh->GetProcMeshSection(S);
				if (!Section) continue;
				for (int32 T=0; T<Section->ProcIndexBuffer.Num()/3; ++T)
				{
					FVector A,B,C,Axis; int32 Segment=INDEX_NONE;
					if (!GetTriangle(*Section,T,A,B,C) || !FindLocalAxis(Mesh,(A+B+C)/3.0,Cut.AxisLocal,Axis,&Segment) || Segment!=Cut.SegmentIndex) continue;
					const FVector P[]={A,B,C}; TArray<FVector> Crossings;
					for (int32 E=0; E<3; ++E)
					{
						const FVector X=P[E],Y=P[(E+1)%3];
						const double DX=FVector::DotProduct(X-Cut.LocalPlanePoint,Normal), DY=FVector::DotProduct(Y-Cut.LocalPlanePoint,Normal);
						FVector Q; bool Has=false;
						if (FMath::Abs(DX)<0.0001) { Q=X; Has=true; }
						else if (DX*DY<0.0) { Q=X+(Y-X)*(DX/(DX-DY)); Has=true; }
						if (Has && !Crossings.ContainsByPredicate([&](const FVector& V){return V.Equals(Q,0.001);})) Crossings.Add(Q);
					}
					if (Crossings.Num()!=2) continue;
					const FVector SurfaceNormal=FVector::CrossProduct(B-A,C-A).GetSafeNormal();
					// Draw both offsets: source winding can face inward after import.
					for (const double Sign : {-1.0,1.0})
					{
						const FVector Offset=SurfaceNormal*Sign*0.08/Scale;
						const int32 Base=Vertices.Num();
						for (const FVector& V : {Crossings[0]-HalfWidth+Offset,Crossings[0]+HalfWidth+Offset,Crossings[1]+HalfWidth+Offset,Crossings[1]-HalfWidth+Offset})
						{ Vertices.Add(V); Normals.Add(SurfaceNormal); UV.Add(FVector2D::ZeroVector); Colors.Add(FLinearColor::Black); Tangents.Add(FProcMeshTangent()); }
						for (const int32 I : {0,1,2,0,2,3,2,1,0,3,2,0}) Indices.Add(Base+I);
					}
				}
			}
		}
		if (!Indices.IsEmpty()) Data->CutMarks->CreateMeshSection_LinearColor(0,Vertices,Indices,Normals,UV,Colors,Tangents,false);
	}

}

// Same steps as a fresh cut, for pieces rebuilt from a save game (TOLWorldSave.cpp).
void TOLCutRestore::RebuildCollision(UProceduralMeshComponent* Mesh) { if (Mesh) RebuildConvexCollision(Mesh); }
void TOLCutRestore::ApplyMass(UProceduralMeshComponent* Mesh, const UTOLCutMeshData* Data) { ApplyPhysicalMass(Mesh,Data); }
void TOLCutRestore::RefreshMarks(UProceduralMeshComponent* Mesh, UTOLCutMeshData* Data, UMaterialInterface* Material)
{
	if (Mesh && Data) RefreshCutMarks(Mesh,Data,Material);
}

UTOLCutTraceComponent::UTOLCutTraceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	// Multiplayer: chops, axe toggles and purchases go to the server through this component's RPCs.
	SetIsReplicatedByDefault(true);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Mark(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	// Tables stay empty here: they come from the owner (B_Character) or UTOLCutSettings at BeginPlay,
	// so moving Content no longer breaks the CDO. Trees come from DT_Tree rows; no hard-coded meshes.
	AxeData.RowName=TEXT("Wa");
	DefaultTreeData.RowName=TEXT("Tree_Wood");
	CutMarkMaterial=Mark.Object;
}

void UTOLCutTraceComponent::ResolveDefaultTables()
{
	const UTOLCutSettings* Settings=GetDefault<UTOLCutSettings>();
	if (!AxeData.DataTable) AxeData.DataTable=UTOLCutSettings::ResolveTable(Settings->AxeTable);
	if (!DefaultTreeData.DataTable) DefaultTreeData.DataTable=UTOLCutSettings::ResolveTable(Settings->TreeTable);
	if (AxeData.DataTable && AxeData.DataTable->FindRowUnchecked(AxeData.RowName)) return;
	const FString Message=FString::Printf(TEXT("Cutting disabled on %s: axe row %s in %s not found (CutTrace AxeData / Project Settings > Game > Tree of Legends Cutting)."),
		*GetNameSafe(GetOwner()),*AxeData.RowName.ToString(),*GetNameSafe(AxeData.DataTable));
	UE_LOG(LogTemp, Error, TEXT("%s"), *Message);
	if (GEngine) GEngine->AddOnScreenDebugMessage(-1,15.f,FColor::Red,Message);
}

namespace
{
	const TCHAR* const TreeMeshPrefix=TEXT("SM_Tree_");
	const TCHAR* const TreeRowPrefix=TEXT("Tree_");

	bool IsTreeRowTable(const UDataTable* Table)
	{
		return Table && Table->GetRowStruct() && Table->GetRowStruct()->IsChildOf(FTOLTreeRow::StaticStruct());
	}

	// "SM_Tree_Oak" -> "Tree_Oak"; NAME_None for meshes outside the naming convention.
	FName ConventionRowName(const FString& MeshName)
	{
		if (!MeshName.StartsWith(TreeMeshPrefix,ESearchCase::CaseSensitive) || MeshName.Len()<=FCString::Strlen(TreeMeshPrefix))
			return NAME_None;
		return FName(FString(TreeRowPrefix)+MeshName.RightChop(FCString::Strlen(TreeMeshPrefix)));
	}
}

UDataTable* UTOLCutTraceComponent::GetTreeTable() const
{
	// Row handles store const tables; the editor sync is the only writer.
	if (TreeTable) return TreeTable.Get();
	if (DefaultTreeData.DataTable) return const_cast<UDataTable*>(DefaultTreeData.DataTable.Get());
	return UTOLCutSettings::ResolveTable(GetDefault<UTOLCutSettings>()->TreeTable);
}

int32 UTOLCutTraceComponent::FindTreeProfileIndex(const UStaticMesh* Mesh) const
{
	if (!Mesh) return INDEX_NONE;
	int32 Found=INDEX_NONE;
	for (int32 I=0; I<DormantTreeProfiles.Num(); ++I)
	{
		if (DormantTreeProfiles[I].Model.Mesh!=Mesh) continue;
		if (Found!=INDEX_NONE) return INDEX_NONE; // Ambiguous configuration must not select arbitrary material data.
		Found=I;
	}
	return Found;
}

int32 UTOLCutTraceComponent::ResolveTreeProfileIndex(const UStaticMesh* Mesh)
{
	if (!Mesh) return INDEX_NONE;
	if (DormantTreeProfiles.ContainsByPredicate([&](const FTOLDormantTreeProfile& P) { return P.Model.Mesh==Mesh; }))
		return FindTreeProfileIndex(Mesh);
	if (NonTreeMeshes.Contains(TObjectKey<UStaticMesh>(Mesh))) return INDEX_NONE;
	FTOLDormantTreeProfile Profile;
	if (!BuildProfileFromTable(const_cast<UStaticMesh*>(Mesh),Profile))
	{
		NonTreeMeshes.Add(TObjectKey<UStaticMesh>(Mesh));
		return INDEX_NONE;
	}
	return DormantTreeProfiles.Add(MoveTemp(Profile));
}

bool UTOLCutTraceComponent::FindTreeModel(UStaticMesh* Mesh, FTOLTreeMeshConfiguration& OutModel) const
{
	const int32 Index=FindTreeProfileIndex(Mesh);
	if (Index!=INDEX_NONE) { OutModel=DormantTreeProfiles[Index].Model; return true; }
	FTOLDormantTreeProfile Profile;
	if (!Mesh || !BuildProfileFromTable(Mesh,Profile)) return false;
	OutModel=Profile.Model;
	return true;
}

bool UTOLCutTraceComponent::BuildProfileFromTable(UStaticMesh* Mesh, FTOLDormantTreeProfile& OutProfile) const
{
	UDataTable* Table=GetTreeTable();
	if (!Mesh || !Table) return false;
	const bool bTyped=IsTreeRowTable(Table);
	FName RowName=NAME_None;
	const TCHAR* How=TEXT("Mesh column");
	if (bTyped)
	{
		// 1. A row whose Mesh column names this exact asset.
		const FSoftObjectPath Path(Mesh);
		for (const TPair<FName,uint8*>& Pair : Table->GetRowMap())
		{
			if (reinterpret_cast<const FTOLTreeRow*>(Pair.Value)->Mesh.ToSoftObjectPath()!=Path) continue;
			if (!RowName.IsNone())
			{
				UE_LOG(LogTemp, Warning, TEXT("Cutting: %s is the Mesh of both %s rows %s and %s; tree disabled."),
					*Mesh->GetName(),*Table->GetName(),*RowName.ToString(),*Pair.Key.ToString());
				return false;
			}
			RowName=Pair.Key;
		}
	}
	const FName Convention=ConventionRowName(Mesh->GetName());
	if (RowName.IsNone() && !Convention.IsNone())
	{
		// 2. Naming convention, only for rows not already claimed by another mesh.
		const uint8* const* Row=Table->GetRowMap().Find(Convention);
		if (Row && (!bTyped || reinterpret_cast<const FTOLTreeRow*>(*Row)->Mesh.IsNull()))
		{
			RowName=Convention; How=TEXT("name");
		}
	}
	FDataTableRowHandle Handle;
	if (!RowName.IsNone()) { Handle.DataTable=Table; Handle.RowName=RowName; }
	else if (!Convention.IsNone() && DefaultTreeData.DataTable && !DefaultTreeData.RowName.IsNone())
	{
		// 3. A new SM_Tree_* mesh without a row stays playable on default values.
		UE_LOG(LogTemp, Warning, TEXT("Cutting: no %s row for %s (expected %s); using default row %s. Run TOL.SyncTreeTable in the editor."),
			*Table->GetName(),*Mesh->GetName(),*Convention.ToString(),*DefaultTreeData.RowName.ToString());
		Handle=DefaultTreeData; How=TEXT("default fallback");
	}
	else return false;

	OutProfile=FTOLDormantTreeProfile();
	OutProfile.Model.Mesh=Mesh;
	OutProfile.Model.TrunkAxisLocal=TrunkAxisLocal;
	OutProfile.TreeData=Handle;
	if (IsTreeRowTable(Handle.DataTable))
		if (const FTOLTreeRow* Row=Handle.DataTable->FindRow<FTOLTreeRow>(Handle.RowName,TEXT("Cutting")))
		{
			OutProfile.ResistanceMultiplier=FMath::Max(Row->ResistanceMultiplier,0.001);
			// A fallback row's authored segments belong to a different mesh.
			if (Handle.RowName==RowName)
			{
				OutProfile.Model.SegmentMode=Row->SegmentMode;
				OutProfile.Model.AuthoredSegments=Row->AuthoredSegments;
			}
			if (!Row->TrunkAxisLocal.IsNearlyZero()) OutProfile.Model.TrunkAxisLocal=Row->TrunkAxisLocal;
		}
	UE_LOG(LogTemp, Display, TEXT("Cutting: %s -> %s row %s (by %s)."),
		*Mesh->GetName(),*GetNameSafe(Handle.DataTable),*Handle.RowName.ToString(),How);
	return true;
}

void UTOLCutTraceComponent::SyncTreeTable()
{
	const int32 Changed=SyncTreeTableWithMeshes(GetTreeTable(),DefaultTreeData.RowName);
	if (Changed>0) NonTreeMeshes.Reset();
}

int32 UTOLCutTraceComponent::SyncTreeTableWithMeshes(UDataTable* Table, FName TemplateRow)
{
#if WITH_EDITOR
	if (!IsTreeRowTable(Table))
	{
		UE_LOG(LogTemp, Error, TEXT("TOL.SyncTreeTable: %s does not use the FTOLTreeRow row type."),*GetNameSafe(Table));
		return -1;
	}
	IAssetRegistry* Registry=IAssetRegistry::Get();
	if (!Registry) return -1;
	TArray<FAssetData> Meshes;
	Registry->GetAssetsByClass(UStaticMesh::StaticClass()->GetClassPathName(),Meshes);
	Meshes.Sort([](const FAssetData& A, const FAssetData& B) { return A.PackageName.LexicalLess(B.PackageName); });
	const FTOLTreeRow* Template=Table->FindRow<FTOLTreeRow>(TemplateRow,TEXT("TOL.SyncTreeTable"),false);
	int32 Added=0, Linked=0;
	for (const FAssetData& Asset : Meshes)
	{
		const FString Package=Asset.PackageName.ToString();
		const FName RowName=ConventionRowName(Asset.AssetName.ToString());
		if (RowName.IsNone() || !Package.StartsWith(TEXT("/Game/")) || Package.StartsWith(TEXT("/Game/_Archive/"))) continue;
		const FSoftObjectPath Path=Asset.GetSoftObjectPath();
		bool bReferenced=false;
		for (const TPair<FName,uint8*>& Pair : Table->GetRowMap())
			bReferenced|=reinterpret_cast<const FTOLTreeRow*>(Pair.Value)->Mesh.ToSoftObjectPath()==Path;
		if (bReferenced) continue;
		if (FTOLTreeRow* Existing=Table->FindRow<FTOLTreeRow>(RowName,TEXT("TOL.SyncTreeTable"),false))
		{
			if (!Existing->Mesh.IsNull())
			{
				UE_LOG(LogTemp, Warning, TEXT("TOL.SyncTreeTable: row %s already uses %s; %s left unassigned."),
					*RowName.ToString(),*Existing->Mesh.ToString(),*Path.ToString());
				continue;
			}
			Table->Modify();
			Existing->Mesh=TSoftObjectPtr<UStaticMesh>(Path);
			++Linked;
			UE_LOG(LogTemp, Display, TEXT("TOL.SyncTreeTable: linked %s to row %s."),*Path.ToString(),*RowName.ToString());
			continue;
		}
		FTOLTreeRow Row=Template ? *Template : FTOLTreeRow();
		Row.DisplayName=FText::FromString(Asset.AssetName.ToString().RightChop(FCString::Strlen(TreeMeshPrefix)));
		Row.Mesh=TSoftObjectPtr<UStaticMesh>(Path);
		Row.SegmentMode=ETOLCutSegmentMode::Automatic;
		Row.AuthoredSegments.Reset();
		Row.TrunkAxisLocal=FVector::UpVector;
		Table->Modify();
		Table->AddRow(RowName,Row);
		++Added;
		UE_LOG(LogTemp, Display, TEXT("TOL.SyncTreeTable: added row %s for %s (values copied from %s)."),
			*RowName.ToString(),*Path.ToString(),Template ? *TemplateRow.ToString() : TEXT("defaults"));
	}
	if (Added+Linked>0)
	{
		Table->HandleDataTableChanged();
		Table->MarkPackageDirty();
	}
	UE_LOG(LogTemp, Display, TEXT("TOL.SyncTreeTable: %s - %d row(s) added, %d linked. Save the table to keep them."),
		*Table->GetName(),Added,Linked);
	return Added+Linked;
#else
	return -1;
#endif
}

#if WITH_EDITOR
static FAutoConsoleCommand GTOLSyncTreeTableCommand(
	TEXT("TOL.SyncTreeTable"),
	TEXT("Adds DT_Tree rows Tree_<X> for SM_Tree_<X> meshes that have none and fills empty Mesh columns."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		const UTOLCutTraceComponent* Defaults=GetDefault<UTOLCutTraceComponent>();
		UTOLCutTraceComponent::SyncTreeTableWithMeshes(Defaults->GetTreeTable(),Defaults->DefaultTreeData.RowName);
	}));
#endif

void UTOLCutTraceComponent::BeginPlay()
{
	Super::BeginPlay();
	ResolveDefaultTables();
	if (GetOwnerRole()==ROLE_Authority)
		if (const UStaticMeshComponent* Axe=TOLFindAxeComponent(GetOwner())) bNetAxeInHand=Axe->IsVisible();
	UWorld* World=GetWorld();
	if (!World || !World->IsGameWorld() || (DormantTreeProfiles.IsEmpty() && !GetTreeTable())) return;
	UTOLTreeActivationSubsystem* Registry=World->GetSubsystem<UTOLTreeActivationSubsystem>();
	if (!Registry || !Registry->PrepareDormantTreesOnce()) return;
	UTOLTreeLeafSubsystem* Leaves=World->GetSubsystem<UTOLTreeLeafSubsystem>();
	// One lightweight pass: no procedural meshes or ticking manager; leaves are one instanced component per tree.
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		UStaticMeshComponent* Source=It->GetStaticMeshComponent();
		const int32 ProfileIndex=Source ? ResolveTreeProfileIndex(Source->GetStaticMesh()) : INDEX_NONE;
		if (ProfileIndex==INDEX_NONE) continue;
		Source->SetSimulatePhysics(false);
		Source->SetComponentTickEnabled(false);
		It->SetActorTickEnabled(false);
		if (Leaves) Leaves->AddDormantLeaves(Source,FTOLTreeMeshConfiguration(DormantTreeProfiles[ProfileIndex].Model));
	}
	if (!Leaves) return;
	// Foliage-painted trees: one leaf component per foliage component, covering all its instances.
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		TInlineComponentArray<UInstancedStaticMeshComponent*> Components(*It);
		for (UInstancedStaticMeshComponent* Instances : Components)
		{
			if (Instances->ComponentHasTag(UTOLTreeLeafSubsystem::LeafTag)) continue;
			const int32 ProfileIndex=ResolveTreeProfileIndex(Instances->GetStaticMesh());
			if (ProfileIndex!=INDEX_NONE)
				Leaves->AddDormantLeaves(Instances,FTOLTreeMeshConfiguration(DormantTreeProfiles[ProfileIndex].Model));
		}
	}
}

bool UTOLCutTraceComponent::TraceCutFromPlayerView(FTOLCutTraceResult& OutResult)
{
	OutResult = FTOLCutTraceResult();
	LastCutFragment = nullptr;
	LastChopResult=FTOLChopResult();

	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* PlayerController = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	UWorld* World = GetWorld();
	if (!PlayerController || !World)
	{
		OnCutTraceCompleted.Broadcast(OutResult);
		return false;
	}

	FVector TraceStart;
	FRotator ViewRotation;
	PlayerController->GetPlayerViewPoint(TraceStart, ViewRotation);
	const FVector Direction = ViewRotation.Vector();
	const FVector TraceEnd = TraceStart + Direction * FMath::Max(TraceDistance, 1.0f);

	// Hint for the local player: a tree whose DT_Tree "Required Axe Level" is above the axe's "Require Level"
	// cannot really be cut (progress x WeakToolEfficiency per missing level, extra wear breaks the axe first).
	// Resolved locally on every machine (the client has no TreeData on replicated trees, so it uses the mesh profile).
	auto HintIfAxeTooWeak=[this,Pawn](const FHitResult& Hit)
	{
		if (!Hit.bBlockingHit || !TOLIsAxeInHand(Pawn)) return;
		AActor* Actor=Hit.GetActor();
		FDataTableRowHandle Row;
		if (const UTOLCutMeshData* Data=Actor ? Actor->FindComponentByClass<UTOLCutMeshData>() : nullptr)
			if (Data->TreeData.DataTable && !Data->TreeData.RowName.IsNone()) Row=Data->TreeData;
		if (!Row.DataTable)
		{
			const UStaticMeshComponent* Source=Cast<UStaticMeshComponent>(Hit.GetComponent());
			if (!Source && Actor && Actor->FindComponentByClass<UTOLCutMeshData>())
				Source=Actor->FindComponentByClass<UStaticMeshComponent>(); // active tree: its hidden source mesh
			const int32 Index=Source ? ResolveTreeProfileIndex(Source->GetStaticMesh()) : INDEX_NONE;
			if (Index==INDEX_NONE) return;
			Row=DormantTreeProfiles[Index].TreeData.DataTable ? DormantTreeProfiles[Index].TreeData : DefaultTreeData;
		}
		double ToolLevel=0.0, RequiredLevel=0.0;
		if (!ReadRowNumber(AxeData,TEXT("requirelevel"),ToolLevel) ||
			!ReadRowNumber(Row,TEXT("requiredaxelevel"),RequiredLevel) || RequiredLevel<=ToolLevel) return;
		UE_LOG(LogTemp, Display, TEXT("Cutting: axe too weak for %s (%s): needs axe level %d, axe %s is level %d."),
			*GetNameSafe(Actor),*Row.RowName.ToString(),FMath::RoundToInt(RequiredLevel),*AxeData.RowName.ToString(),
			FMath::RoundToInt(ToolLevel));
		UTOLCenterHint::Show(Pawn,FText::Format(NSLOCTEXT("TOLCutting","AxeTooWeak",
			"Can't cut this tree - needs axe LVL {0}  (yours: LVL {1})"),
			FText::AsNumber(FMath::RoundToInt(RequiredLevel)),FText::AsNumber(FMath::RoundToInt(ToolLevel))),2.5f);
	};

	if (GetOwnerRole() != ROLE_Authority)
	{
		// Multiplayer client: the server traces the same view, cuts, and replicates the result. Here only the
		// targeting answer Blueprint asks for.
		ServerChop(TraceStart, Direction);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(TOLCutTrace), true);
		QueryParams.AddIgnoredActor(GetOwner());
		QueryParams.bReturnFaceIndex = true;
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, TraceChannel.GetValue(), QueryParams))
		{
			ComputeCutPlaneFromHit(Hit, OutResult);
			OutResult.Hit = Hit;
			HintIfAxeTooWeak(Hit);
		}
		OnCutTraceCompleted.Broadcast(OutResult);
		return OutResult.bValidTreeHit;
	}
	const bool bValid=TraceAndChop(TraceStart, TraceEnd, OutResult);
	HintIfAxeTooWeak(OutResult.Hit);
	return bValid;
}

void UTOLCutTraceComponent::ServerChop_Implementation(FVector_NetQuantize100 TraceStart, FVector_NetQuantizeNormal Direction)
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	UWorld* World = GetWorld();
	if (!Pawn || !World || Direction.IsNearlyZero() || TraceStart.ContainsNaN()) return;
	// More than ~12 hits a second is input spam, not chopping.
	const double Now = World->GetTimeSeconds();
	if (LastServerChopTime >= 0.0 && Now - LastServerChopTime < 0.08) return;
	LastServerChopTime = Now;
	// The view has to be the player's camera, near the pawn.
	if (FVector::DistSquared(FVector(TraceStart), Pawn->GetActorLocation()) > FMath::Square(300.0)) return;
	if (!TOLIsAxeInHand(Pawn)) return; // B_Character only chops with the axe in hand; same rule here
	FTOLCutTraceResult Result;
	TraceAndChop(TraceStart, TraceStart + FVector(Direction).GetSafeNormal() * FMath::Max(TraceDistance, 1.0f), Result);
}

bool UTOLCutTraceComponent::TraceAndChop(const FVector& TraceStart, const FVector& TraceEnd, FTOLCutTraceResult& OutResult)
{
	OutResult = FTOLCutTraceResult();
	LastCutFragment = nullptr;
	LastChopResult = FTOLChopResult();
	UWorld* World = GetWorld();
	if (!World)
	{
		OnCutTraceCompleted.Broadcast(OutResult);
		return false;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(TOLCutTrace), true);
	QueryParams.AddIgnoredActor(GetOwner());
	QueryParams.bReturnFaceIndex = true;

	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, TraceChannel.GetValue(), QueryParams))
	{
		OutResult.Hit = Hit;
		if (bCutOnValidTrace)
		{
			FTOLChopResult Chop;
			ApplyTreeHit(Hit,OutResult,Chop);
		}
		else ComputeCutPlaneFromHit(Hit,OutResult);
	}

	if (bDrawDebug)
	{
		DrawCutDebug(TraceStart, TraceEnd, OutResult);
	}

	OnCutTraceCompleted.Broadcast(OutResult);
	return OutResult.bValidTreeHit;
}

bool UTOLCutTraceComponent::ComputeCutPlaneFromHit(const FHitResult& Hit, FTOLCutTraceResult& OutResult) const
{
	OutResult = FTOLCutTraceResult();
	OutResult.Hit = Hit;

	const AActor* HitActor = Hit.GetActor();
	UProceduralMeshComponent* HitMesh = Cast<UProceduralMeshComponent>(Hit.GetComponent());
	const UTOLCutMeshData* ExistingData=HitActor ? HitActor->FindComponentByClass<UTOLCutMeshData>() : nullptr;
	const FVector PreferredDirection = ExistingData ? ExistingData->GetTrunkAxis(TrunkAxisLocal) : TrunkAxisLocal.GetSafeNormal();
	if (!Hit.bBlockingHit || !HitActor || !HitMesh ||
		!(HitActor->IsA<ATOLCutFragment>() || (CuttableTreeClass && HitActor->IsA(CuttableTreeClass))) ||
		PreferredDirection.IsNearlyZero())
	{
		return false;
	}

	const FTransform ComponentTransform = HitMesh->GetComponentTransform();
	const FVector Scale = ComponentTransform.GetScale3D();
	if (Hit.ImpactPoint.ContainsNaN() || ComponentTransform.ContainsNaN() ||
		FMath::IsNearlyZero(Scale.X) || FMath::IsNearlyZero(Scale.Y) || FMath::IsNearlyZero(Scale.Z))
	{
		return false;
	}
	OutResult.LocalHitPoint = ComponentTransform.InverseTransformPosition(Hit.ImpactPoint);
	int32 SectionIndex = INDEX_NONE;
	int32 TriangleIndex = INDEX_NONE;
	if (!FindHitTriangle(HitMesh, Hit.FaceIndex, OutResult.LocalHitPoint, SectionIndex, TriangleIndex))
	{
		return false;
	}
	const FProcMeshSection* Section = HitMesh->GetProcMeshSection(SectionIndex);
	FVector Axis;
	if (!Section || !FindLocalAxis(HitMesh, OutResult.LocalHitPoint, PreferredDirection, Axis))
	{
		return false;
	}

	OutResult.DistanceAlongTrunkLocal = FVector::DotProduct(OutResult.LocalHitPoint, Axis);
	OutResult.LocalPlanePoint = OutResult.LocalHitPoint;
	OutResult.WorldPlanePoint = Hit.ImpactPoint;
	// The world plane is perpendicular to the actual transformed segment direction.
	OutResult.WorldPlaneNormal = ComponentTransform.TransformVector(Axis).GetSafeNormal();
	// Pull that plane normal back with the transpose, keeping both plane outputs
	// consistent even when the component has nonuniform or mirrored scale.
	OutResult.LocalPlaneNormal = (Scale * ComponentTransform.InverseTransformVectorNoScale(
		OutResult.WorldPlaneNormal)).GetSafeNormal();
	OutResult.bValidTreeHit = !OutResult.WorldPlaneNormal.IsNearlyZero();
	return OutResult.bValidTreeHit;
}

bool UTOLCutTraceComponent::EquipAxe(FDataTableRowHandle Row, double RemainingDurability)
{
	// Multiplayer: the server owns the axe (clients go through BuyAxe); a local change would only desync.
	if (GetOwnerRole()!=ROLE_Authority) return false;
	double Power=0.0, Tier=0.0;
	if (!FMath::IsFinite(RemainingDurability) || RemainingDurability<0.0 ||
		!ReadRowNumber(Row,TEXT("chopdamage"),Power) || !ReadRowNumber(Row,TEXT("requirelevel"),Tier) || Power<=0.0) return false;
	AxeData=Row; ToolDurability=RemainingDurability;
	ApplyAxeVisual();
	return true;
}

void UTOLCutTraceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UTOLCutTraceComponent, AxeData);
	DOREPLIFETIME_CONDITION(UTOLCutTraceComponent, ToolDurability, COND_OwnerOnly);
	DOREPLIFETIME(UTOLCutTraceComponent, bNetAxeInHand);
}

void UTOLCutTraceComponent::ApplyAxeVisual()
{
	UStaticMeshComponent* Axe=TOLFindAxeComponent(GetOwner());
	if (!Axe || !AxeData.DataTable || AxeData.RowName.IsNone()) return;
	// Same as the shop and the save game did: only columns that are set replace the mesh / material.
	if (UStaticMesh* Mesh=Cast<UStaticMesh>(ReadRowObject(AxeData,TEXT("mesh")))) Axe->SetStaticMesh(Mesh);
	if (UMaterialInterface* Material=Cast<UMaterialInterface>(ReadRowObject(AxeData,TEXT("material")))) Axe->SetMaterial(0,Material);
}

void UTOLCutTraceComponent::OnRep_AxeData()
{
	ApplyAxeVisual();
}

void UTOLCutTraceComponent::SetAxeInHand(bool bInHand)
{
	if (UStaticMeshComponent* Axe=TOLFindAxeComponent(GetOwner())) Axe->SetVisibility(bInHand);
	if (GetOwnerRole()==ROLE_Authority) bNetAxeInHand=bInHand;
	else ServerSetAxeInHand(bInHand);
}

void UTOLCutTraceComponent::ServerSetAxeInHand_Implementation(bool bInHand)
{
	SetAxeInHand(bInHand);
}

void UTOLCutTraceComponent::OnRep_AxeInHand()
{
	// The owning player already shows its own (newer) choice; this is for everyone else.
	const APawn* Pawn=Cast<APawn>(GetOwner());
	if (Pawn && Pawn->IsLocallyControlled()) return;
	if (UStaticMeshComponent* Axe=TOLFindAxeComponent(GetOwner())) Axe->SetVisibility(bNetAxeInHand);
}

void UTOLCutTraceComponent::BuyAxe(FDataTableRowHandle Row)
{
	if (GetOwnerRole()==ROLE_Authority) ServerBuyAxe_Implementation(Row);
	else ServerBuyAxe(Row);
}

void UTOLCutTraceComponent::ServerBuyAxe_Implementation(FDataTableRowHandle Row)
{
	if (!Row.DataTable || Row.RowName.IsNone() || !Row.DataTable->FindRowUnchecked(Row.RowName)) return;
	// Only axes of the equipped axe's table, and not the one already in hand (the shop shows it as EQUIPPED).
	if (AxeData.DataTable && Row.DataTable!=AxeData.DataTable) return;
	if (Row.DataTable==AxeData.DataTable && Row.RowName==AxeData.RowName) return;
	double Cost=0.0;
	ReadRowNumber(Row,TEXT("cost"),Cost);
	Cost=FMath::Max(0.0,Cost);
	UActorComponent* Stats=FindPlayerStats(GetOwner());
	double Money=0.0;
	if (Cost>0.0 && (!Stats || !ReadStatValue(Stats,MoneyStatName,Money) || Money+0.0001<Cost))
	{
		UE_LOG(LogTemp, Display, TEXT("Shop: %s can't afford %s (%.2f / %.2f)."),*GetNameSafe(GetOwner()),*Row.RowName.ToString(),Money,Cost);
		return;
	}
	// A new axe starts with the row's "Durability" column (DT_Axe); NewAxeDurability is the fallback.
	double StartDurability=NewAxeDurability, RowDurability=0.0;
	if (ReadRowNumber(Row,TEXT("durability"),RowDurability) && RowDurability>0.0) StartDurability=RowDurability;
	if (!EquipAxe(Row,StartDurability)) return;
	if (Cost>0.0) WriteStatValue(Stats,MoneyStatName,Money-Cost);
	UE_LOG(LogTemp, Display, TEXT("Shop: %s bought %s for %.2f."),*GetNameSafe(GetOwner()),*Row.RowName.ToString(),Cost);
}

double UTOLCutTraceComponent::GetAxeMaxDurability() const
{
	double RowDurability=0.0;
	if (ReadRowNumber(AxeData,TEXT("durability"),RowDurability) && RowDurability>0.0) return RowDurability;
	return NewAxeDurability;
}

double UTOLCutTraceComponent::GetAxeRepairCost() const
{
	// DT_Axe "Repair Cost" is the price of a full repair (durability 0). The player pays only for the missing part:
	// Iron 5$ -> durability 50/100 costs 2.50$, 99/100 costs 0.05$. Rounded up to whole cents, so a worn axe is never free.
	double FullCost=0.0;
	ReadRowNumber(AxeData,TEXT("repaircost"),FullCost);
	if (!(FullCost>0.0)) return 0.0;
	const double MaxDurability=GetAxeMaxDurability();
	const double Missing=MaxDurability>0.0 && FMath::IsFinite(ToolDurability) ?
		FMath::Clamp(1.0-ToolDurability/MaxDurability,0.0,1.0) : 1.0;
	return FMath::Max(0.0,FMath::CeilToDouble(FullCost*Missing*100.0-1e-6)/100.0);
}

void UTOLCutTraceComponent::RepairAxe()
{
	if (GetOwnerRole()==ROLE_Authority) ServerRepairAxe_Implementation();
	else ServerRepairAxe();
}

void UTOLCutTraceComponent::ServerRepairAxe_Implementation()
{
	if (!AxeData.DataTable || AxeData.RowName.IsNone() || !AxeData.DataTable->FindRowUnchecked(AxeData.RowName))
	{
		UE_LOG(LogTemp, Display, TEXT("Repair rejected: %s has no axe."),*GetNameSafe(GetOwner()));
		return;
	}
	const double MaxDurability=GetAxeMaxDurability();
	if (FMath::IsFinite(ToolDurability) && ToolDurability>=MaxDurability-0.0001)
	{
		UE_LOG(LogTemp, Display, TEXT("Repair rejected: %s's %s is not damaged (%.1f / %.1f)."),
			*GetNameSafe(GetOwner()),*AxeData.RowName.ToString(),ToolDurability,MaxDurability);
		return;
	}
	const double Cost=GetAxeRepairCost();
	UActorComponent* Stats=FindPlayerStats(GetOwner());
	double Money=0.0;
	if (Cost>0.0 && (!Stats || !ReadStatValue(Stats,MoneyStatName,Money) || Money+0.0001<Cost))
	{
		UE_LOG(LogTemp, Display, TEXT("Repair rejected: %s can't afford %s (%.2f / %.2f)."),
			*GetNameSafe(GetOwner()),*AxeData.RowName.ToString(),Money,Cost);
		return;
	}
	const double Before=ToolDurability;
	ToolDurability=MaxDurability;
	if (Cost>0.0) WriteStatValue(Stats,MoneyStatName,Money-Cost);
	UE_LOG(LogTemp, Display, TEXT("Shop: %s repaired %s (%.1f -> %.1f) for %.2f."),
		*GetNameSafe(GetOwner()),*AxeData.RowName.ToString(),Before,MaxDurability,Cost);
}

void UTOLCutTraceComponent::GetShopSlotState(FDataTableRowHandle Row, FText& ButtonText, bool& bEnabled) const
{
	ButtonText=FText::FromString(TEXT("BUY"));
	bEnabled=false;
	if (!Row.DataTable || Row.RowName.IsNone() || !Row.DataTable->FindRowUnchecked(Row.RowName)) return;
	double Money=0.0;
	const UActorComponent* Stats=FindPlayerStats(GetOwner());
	const bool bHasMoney=Stats && ReadStatValue(Stats,MoneyStatName,Money);
	const bool bEquipped=Row.RowName==AxeData.RowName && (!AxeData.DataTable || Row.DataTable==AxeData.DataTable);
	if (bEquipped)
	{
		if (FMath::IsFinite(ToolDurability) && ToolDurability>=GetAxeMaxDurability()-0.0001)
		{
			ButtonText=FText::FromString(TEXT("EQUIPPED"));
			return;
		}
		const double Cost=GetAxeRepairCost();
		// Fixed "5" / "2.50" (culture-independent, the editor culture would print "2,5").
		const FString Price=FMath::IsNearlyEqual(Cost,FMath::RoundToDouble(Cost),1e-6) ?
			FString::Printf(TEXT("%lld"),static_cast<long long>(FMath::RoundToDouble(Cost))) : FString::Printf(TEXT("%.2f"),Cost);
		ButtonText=Cost>0.0 ? FText::FromString(FString::Printf(TEXT("REPAIR $%s"),*Price))
			: FText::FromString(TEXT("REPAIR FREE"));
		bEnabled=Cost<=0.0 || (bHasMoney && Money+0.0001>=Cost);
		return;
	}
	double Cost=0.0;
	ReadRowNumber(Row,TEXT("cost"),Cost);
	Cost=FMath::Max(0.0,Cost);
	ButtonText=FText::FromString(Cost>0.0 ? TEXT("BUY") : TEXT("FREE"));
	bEnabled=Cost<=0.0 || (bHasMoney && Money+0.0001>=Cost);
}

void UTOLCutTraceComponent::ShopSlotPressed(FDataTableRowHandle Row)
{
	const bool bEquipped=Row.RowName==AxeData.RowName && (!AxeData.DataTable || Row.DataTable==AxeData.DataTable);
	if (bEquipped) RepairAxe();
	else BuyAxe(Row);
}

bool UTOLCutTraceComponent::SetDormantTreeUnitPrice(UStaticMesh* Model,int64 PricePerM3Minor)
{
	if (!Model || PricePerM3Minor<0 || PricePerM3Minor>TOLCutValuation::MaxMoney) return false;
	const int32 Index=ResolveTreeProfileIndex(Model);
	if (Index==INDEX_NONE) return false;
	DormantTreeProfiles[Index].UnitPricePerM3Minor=PricePerM3Minor;
	return true;
}

bool UTOLCutTraceComponent::CalculateChopValues(FDataTableRowHandle Material, double Resistance,
	double& OutGain, double& OutWear, double& OutHealth) const
{
	OutGain=0.0; OutWear=0.0; OutHealth=0.0;
	double Power=0.0, ToolTier=0.0, RequiredTier=0.0;
	if (!FMath::IsFinite(ToolDurability) || ToolDurability<=0.0 ||
		!ReadRowNumber(AxeData,TEXT("chopdamage"),Power) || !ReadRowNumber(AxeData,TEXT("requirelevel"),ToolTier) ||
		!ReadRowNumber(Material,TEXT("maxhealth"),OutHealth) || !ReadRowNumber(Material,TEXT("requiredaxelevel"),RequiredTier) ||
		Power<=0.0 || OutHealth<=0.0 || !FMath::IsFinite(Resistance) || Resistance<=0.0 ||
		!FMath::IsFinite(WeakToolEfficiency) || !FMath::IsFinite(ExtraWearPerMissingTier) ||
		!FMath::IsFinite(DurabilityLossPerHit)) return false;
	const double MissingTiers=FMath::Clamp(RequiredTier-ToolTier,0.0,32.0);
	OutGain=Power/Resistance*FMath::Pow(FMath::Clamp(WeakToolEfficiency,0.001,1.0),MissingTiers);
	OutWear=FMath::Min(ToolDurability,FMath::Max(DurabilityLossPerHit,0.0)*
		(1.0+MissingTiers*FMath::Max(ExtraWearPerMissingTier,0.0)));
	return FMath::IsFinite(OutGain) && OutGain>0.0 && FMath::IsFinite(OutWear);
}

bool UTOLCutTraceComponent::ApplyTreeHit(const FHitResult& Hit, FTOLCutTraceResult& OutTrace, FTOLChopResult& OutChop)
{
	LastCutFragment=nullptr;
	OutChop=FTOLChopResult();
	if (ComputeCutPlaneFromHit(Hit,OutTrace)) return ApplyChop(OutTrace,OutChop);
	if (TryActivateTree(Hit,OutTrace,OutChop)) return true;
	if (OutTrace.bValidTreeHit) return false; // Existing active tree already published a rejected chop.
	OutChop.DurabilityRemaining=ToolDurability;
	OutChop.bToolBroken=ToolDurability<=0.0;
	LastChopResult=OutChop;
	OnChopCompleted.Broadcast(OutChop);
	return false;
}

bool UTOLCutTraceComponent::TryActivateTree(const FHitResult& Hit, FTOLCutTraceResult& OutTrace, FTOLChopResult& OutChop)
{
	// Dormant trees are either placed Static Mesh Actors or instances painted with the Foliage tool
	// (UFoliageInstancedStaticMeshComponent derives from UInstancedStaticMeshComponent; Hit.Item = instance).
	UInstancedStaticMeshComponent* Instances=Cast<UInstancedStaticMeshComponent>(Hit.GetComponent());
	const int32 InstanceIndex=Instances ? Hit.Item : INDEX_NONE;
	AStaticMeshActor* Original=Instances ? nullptr : Cast<AStaticMeshActor>(Hit.GetActor());
	UStaticMeshComponent* Source=Instances ? Instances : (Original ? Original->GetStaticMeshComponent() : nullptr);
	UWorld* World=GetWorld();
	if (!Hit.bBlockingHit || !World || !Source || Source!=Hit.GetComponent() ||
		Source->GetWorld()!=World || Hit.ImpactPoint.ContainsNaN() || !CuttableTreeClass) return false;
	if (Instances && !Instances->IsValidInstance(InstanceIndex)) return false;
	UTOLTreeActivationSubsystem* Registry=World->GetSubsystem<UTOLTreeActivationSubsystem>();
	if (!Registry) return false;
	auto RemapHit=[&](AActor* Actor, UProceduralMeshComponent* Mesh)
	{
		FHitResult Contact(Actor,Mesh,Hit.ImpactPoint,Hit.ImpactNormal);
		Contact.bBlockingHit=true; Contact.ImpactPoint=Hit.ImpactPoint;
		Contact.TraceStart=Hit.TraceStart; Contact.TraceEnd=Hit.TraceEnd; Contact.FaceIndex=INDEX_NONE;
		return Contact;
	};
	// A stale reference to the hidden source routes to its existing active body.
	// Foliage instances are removed on activation instead, so they never have a registry entry.
	if (AActor* Active=Instances ? nullptr : Registry->GetActiveTree(Source))
	{
		UTOLCutMeshData* Data=Active->FindComponentByClass<UTOLCutMeshData>();
		UProceduralMeshComponent* Mesh=Data ? Data->GetBoundMesh() : nullptr;
		return Data && Mesh && ComputeCutPlaneFromHit(RemapHit(Active,Mesh),OutTrace) && ApplyChop(OutTrace,OutChop);
	}
	if (!Source->IsVisible() || Source->bHiddenInGame || (Original && Original->IsHidden())) return false;
	const int32 ProfileIndex=ResolveTreeProfileIndex(Source->GetStaticMesh());
	if (ProfileIndex==INDEX_NONE) return false;
	// Copy: spawning below may run Blueprint code that resolves more profiles and grows the array.
	const FTOLDormantTreeProfile ProfileCopy=DormantTreeProfiles[ProfileIndex];
	const FTOLDormantTreeProfile* Profile=&ProfileCopy;
	double Gain=0.0, Wear=0.0, Health=0.0;
	if (!Profile || !CalculateChopValues(Profile->TreeData,Profile->ResistanceMultiplier,Gain,Wear,Health)) return false;
	FTransform Transform=Source->GetComponentTransform();
	if (Instances && !Instances->GetInstanceTransform(InstanceIndex,Transform,/*bWorldSpace=*/true)) return false;
	const FVector Scale=Transform.GetScale3D();
	if (Transform.ContainsNaN() || FMath::IsNearlyZero(Scale.X) || FMath::IsNearlyZero(Scale.Y) ||
		FMath::IsNearlyZero(Scale.Z) || !Registry->BeginActivation(Source)) return false;
	const double DurabilityBefore=ToolDurability;
	AActor* Candidate=World->SpawnActorDeferred<AActor>(CuttableTreeClass,Transform,nullptr,nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn,ESpawnActorScaleMethod::OverrideRootScale);
	auto Rollback=[&]()
	{
		if (IsValid(LastCutFragment)) LastCutFragment->Destroy();
		LastCutFragment=nullptr;
		if (IsValid(Candidate)) Candidate->Destroy();
		Registry->AbortActivation(Source);
		ToolDurability=DurabilityBefore;
		OutTrace=FTOLCutTraceResult(); OutTrace.Hit=Hit; OutChop=FTOLChopResult();
		return false;
	};
	if (!Candidate) return Rollback();
	Candidate->SetActorHiddenInGame(true);
	Candidate->SetActorEnableCollision(false);
	if (Original) Candidate->Tags=Original->Tags;
	Candidate->FinishSpawning(Transform,false,nullptr,ESpawnActorScaleMethod::OverrideRootScale);
	UTOLCutMeshData* Data=Candidate->FindComponentByClass<UTOLCutMeshData>();
	UStaticMeshComponent* CandidateSource=Candidate->FindComponentByClass<UStaticMeshComponent>();
	UProceduralMeshComponent* Mesh=Candidate->FindComponentByClass<UProceduralMeshComponent>();
	FString Error;
	if (!Data || !CandidateSource || !Mesh || !Data->ConfigureMaterial(Profile->TreeData,Profile->ResistanceMultiplier)) return Rollback();
	CandidateSource->EmptyOverrideMaterials();
	for (int32 I=0; I<Source->GetNumMaterials(); ++I) CandidateSource->SetMaterial(I,Source->GetMaterial(I));
	if (!Data->ConfigureModel(Profile->Model,CandidateSource,Mesh,Error) ||
		!Mesh->GetComponentTransform().Equals(Transform,0.01) ||
		!ComputeCutPlaneFromHit(RemapHit(Candidate,Mesh),OutTrace)) return Rollback();
	const int64 UnitPriceMinor=ResolveUnitPriceMinor(*Profile);
	if (!Data->ConfigureValuation(UnitPriceMinor,Error) && UnitPriceMinor!=0) return Rollback();
	// Before the first chop, so a one-hit fell already carries leaves onto its fragment.
	// They are owned by Candidate / the fragment, so Rollback destroys them too.
	UTOLTreeLeafSubsystem* Leaves=World->GetSubsystem<UTOLTreeLeafSubsystem>();
	if (Leaves) Leaves->SpawnLeaves(Mesh,Profile->Model);
	{
		// Publish notifications only after committing, so callbacks cannot observe a half-activated tree.
		TGuardValue<bool> Deferred(bDeferChopNotifications,true);
		if (!ApplyChop(OutTrace,OutChop) || OutChop.ProgressGain<=0.0) return Rollback();
	}
	// The original stays intact and visible until conversion AND the first chop both succeed.
	if (Instances)
	{
		// Instance indices are not stable (removal swaps), so removing the instance is the commit;
		// the lock is only held for the duration of this synchronous activation.
		if (!Instances->RemoveInstance(InstanceIndex)) return Rollback();
		Registry->AbortActivation(Source);
		if (Leaves) Leaves->RemoveDormantInstanceLeaves(Instances,Transform,Profile->Model);
	}
	else
	{
		if (!Registry->CommitActivation(Source,Candidate)) return Rollback();
		Source->SetSimulatePhysics(false);
		Source->SetVisibility(false,true);
		Source->SetHiddenInGame(true,true);
		Source->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	// Remembered for save games, and so the tree stays removed when its World Partition cell streams back in.
	if (UTOLWorldStateSubsystem* WorldState=UTOLWorldStateSubsystem::Get(this))
		WorldState->RecordActivation(World,Source,Transform,Candidate);
	Candidate->SetActorHiddenInGame(false);
	Candidate->SetActorEnableCollision(true);
	// While actor collision was disabled, SetCollisionEnabled(NoCollision) could early-out
	// against the actor's effective state without updating the component's body setting.
	CandidateSource->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (Data->CutMarks) Data->CutMarks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	// Multiplayer: clients build this tree from a snapshot (a fresh tree has no geometry change of its own).
	Data->PublishNetGeometry();
	LastActivatedTree=Candidate;
	LastChopResult=OutChop;
	if (OutChop.bTreeCut && LastCutFragment) OnSegmentCutCompleted.Broadcast(OutTrace,LastCutFragment);
	OnChopCompleted.Broadcast(OutChop);
	return true;
}

bool UTOLCutTraceComponent::ApplyChop(const FTOLCutTraceResult& Cut, FTOLChopResult& OutResult)
{
	OutResult=FTOLChopResult(); LastCutFragment=nullptr;
	auto Finish=[&](bool Applied)
	{
		OutResult.bApplied=Applied;
		OutResult.DurabilityRemaining=ToolDurability;
		OutResult.bToolBroken=ToolDurability<=0.0;
		LastChopResult=OutResult;
		if (!bDeferChopNotifications) OnChopCompleted.Broadcast(OutResult);
		return Applied;
	};
	FTOLCutTraceResult Current;
	if (!FMath::IsFinite(ToolDurability) || ToolDurability<=0.0 || !Cut.bValidTreeHit ||
		!ComputeCutPlaneFromHit(Cut.Hit,Current) || !Current.WorldPlanePoint.Equals(Cut.WorldPlanePoint,0.1)) return Finish(false);
	UProceduralMeshComponent* Mesh=Cast<UProceduralMeshComponent>(Current.Hit.GetComponent());
	UTOLCutMeshData* Data=GetCutData(Mesh);
	if (!Data) return Finish(false);
	if (!Data->TreeData.DataTable) Data->TreeData=DefaultTreeData;
	double Gain=0.0, Wear=0.0, Health=0.0;
	if (!CalculateChopValues(Data->TreeData,Data->ResistanceMultiplier,Gain,Wear,Health)) return Finish(false);
	FVector Axis; int32 Segment=INDEX_NONE;
	if (!FindLocalAxis(Mesh,Current.LocalHitPoint,TrunkAxisLocal.GetSafeNormal(),Axis,&Segment)) return Finish(false);
	const FTransform Transform=Mesh->GetComponentTransform();
	const FVector WorldAxis=Transform.TransformVector(Axis).GetSafeNormal();
	int32 CutIndex=INDEX_NONE; double Nearest=FMath::Max(CutMergeDistance,0.0);
	for (int32 I=0; I<Data->ActiveCuts.Num(); ++I)
	{
		const FTOLActiveCut& Active=Data->ActiveCuts[I];
		if (Active.SegmentIndex!=Segment) continue;
		const double Distance=FMath::Abs(FVector::DotProduct(Current.WorldPlanePoint-
			Transform.TransformPosition(Active.LocalPlanePoint),WorldAxis));
		if (Distance<=Nearest) { Nearest=Distance; CutIndex=I; }
	}
	FVector PlanePoint=CutIndex==INDEX_NONE ? Current.LocalHitPoint : Data->ActiveCuts[CutIndex].LocalPlanePoint;
	if (CutIndex==INDEX_NONE)
	{
		// Validate a new cut before any progress is spent on it. Near a fork the exact hit plane can be
		// impossible to cut cleanly; start the groove at the nearest position along the branch that is.
		FBranchCutPlan Plan; FString Reason;
		if (!PlanBranchCut(Mesh,Current.Hit,Current.LocalHitPoint,Transform.TransformPosition(Current.LocalHitPoint),
			Current.WorldPlaneNormal,TrunkAxisLocal,MinimumPieceLength,/*bAllowShift=*/true,Plan,Reason))
		{
			// Hitting next to a fresh cap is normal play (extra clicks after a cut), not worth a log line.
			if (Reason.StartsWith(TEXT("too close")))
			{
				UE_LOG(LogTemp, Verbose, TEXT("Cutting: hit on %s too close to the end of the piece; ignored."),*GetNameSafe(Mesh->GetOwner()));
			}
			else
			{
				UE_LOG(LogTemp, Display, TEXT("Cutting: no cuttable position near the hit on %s, segment %d: %s"),
					*GetNameSafe(Mesh->GetOwner()),Segment,*Reason);
			}
			return Finish(false);
		}
		PlanePoint=Plan.PlaneLocal;
		if (Plan.Shift!=0.0)
		{
			UE_LOG(LogTemp, Verbose, TEXT("Cutting: new cut on %s moved %.1f cm along segment %d (%s at the hit)."),
				*GetNameSafe(Mesh->GetOwner()),Plan.Shift,Segment,*Reason);
			// The moved groove may coincide with one already in progress: keep chopping that one.
			double Merge=FMath::Max(CutMergeDistance,0.0);
			for (int32 I=0; I<Data->ActiveCuts.Num(); ++I)
			{
				const FTOLActiveCut& Existing=Data->ActiveCuts[I];
				if (Existing.SegmentIndex!=Segment) continue;
				const double Distance=FMath::Abs(FVector::DotProduct(Plan.PlaneWorld-
					Transform.TransformPosition(Existing.LocalPlanePoint),WorldAxis));
				if (Distance<=Merge) { Merge=Distance; CutIndex=I; }
			}
			if (CutIndex!=INDEX_NONE) PlanePoint=Data->ActiveCuts[CutIndex].LocalPlanePoint;
		}
	}
	if (!HasCutClearance(Mesh,Segment,PlanePoint,Axis,MinimumPieceLength)) return Finish(false);
	if (CutIndex==INDEX_NONE)
	{
		FTOLActiveCut Active; Active.Id=FGuid::NewGuid(); Active.SegmentIndex=Segment;
		Active.LocalPlanePoint=PlanePoint; Active.AxisLocal=Axis; Active.RequiredProgress=Health;
		CutIndex=Data->ActiveCuts.Add(Active);
	}
	FTOLActiveCut Active=Data->ActiveCuts[CutIndex];
	const double Previous=Active.Progress;
	Active.Progress=FMath::Min(Active.RequiredProgress,Previous+Gain);
	OutResult.CutId=Active.Id;
	OutResult.ProgressGain=Active.Progress-Previous;
	OutResult.ProgressNormalized=Active.Progress/Active.RequiredProgress;
	OutResult.WorldPlanePoint=Transform.TransformPosition(Active.LocalPlanePoint);
	if (Active.Progress>=Active.RequiredProgress)
	{
		ATOLCutFragment* Fragment=nullptr;
		if (!SliceAtPlane(Current,OutResult.WorldPlanePoint,Fragment))
		{
			// An unsuccessful geometric operation neither spends wear nor completes progress.
			if (Previous==0.0) Data->ActiveCuts.RemoveAt(CutIndex);
			OutResult.ProgressGain=0.0; OutResult.ProgressNormalized=Previous/Active.RequiredProgress;
			return Finish(false);
		}
		Data->ActiveCuts.RemoveAll([&](const FTOLActiveCut& Item){return Item.Id==Active.Id;});
		UTOLCutMeshData* Other=Fragment->FindComponentByClass<UTOLCutMeshData>();
		Other->ActiveCuts.RemoveAll([&](const FTOLActiveCut& Item){return Item.Id==Active.Id;});
		RefreshCutMarks(Mesh,Data,CutMarkMaterial); RefreshCutMarks(Fragment->CutMesh,Other,CutMarkMaterial);
		Data->PublishNetCuts(); Other->PublishNetCuts();
		LastCutFragment=Fragment; OutResult.bTreeCut=true;
		FTOLCutTraceResult Completed=Current;
		Completed.WorldPlanePoint=OutResult.WorldPlanePoint; Completed.LocalPlanePoint=Active.LocalPlanePoint;
		if (!bDeferChopNotifications) OnSegmentCutCompleted.Broadcast(Completed,Fragment);
	}
	else
	{
		Data->ActiveCuts[CutIndex]=Active;
		RefreshCutMarks(Mesh,Data,CutMarkMaterial);
		Data->PublishNetCuts();
	}
	Data->MarkChopped();
	ToolDurability=FMath::Max(0.0,ToolDurability-Wear); OutResult.DurabilityLoss=Wear;
	return Finish(true);
}

bool UTOLCutTraceComponent::CutHitSegment(const FTOLCutTraceResult& Cut, ATOLCutFragment*& OutFragment)
{
	OutFragment = nullptr;
	FTOLCutTraceResult Current;
	if (!Cut.bValidTreeHit || !ComputeCutPlaneFromHit(Cut.Hit, Current) ||
		!Current.WorldPlanePoint.Equals(Cut.WorldPlanePoint, 0.1) ||
		!Current.WorldPlaneNormal.Equals(Cut.WorldPlaneNormal, 0.01))
	{
		return false;
	}

	return SliceAtPlane(Current,Current.WorldPlanePoint,OutFragment);
}

bool UTOLCutTraceComponent::SliceAtPlane(const FTOLCutTraceResult& Current, const FVector& WorldPlanePoint, ATOLCutFragment*& OutFragment)
{
	OutFragment=nullptr;
	UProceduralMeshComponent* SourceMesh = Cast<UProceduralMeshComponent>(Current.Hit.GetComponent());
	UWorld* World = GetWorld();
	if (!SourceMesh || !World)
	{
		return false;
	}
	UTOLCutMeshData* SourceData=GetCutData(SourceMesh);
	if (!SourceData) return false;
	// ApplyChop already plans new cuts at a valid position; shifting here covers cuts whose geometry
	// changed since they were started (another cut nearby) and direct CutHitSegment calls.
	FBranchCutPlan Plan; FString BranchReason;
	if (!PlanBranchCut(SourceMesh,Current.Hit,Current.LocalHitPoint,WorldPlanePoint,Current.WorldPlaneNormal,
		TrunkAxisLocal,MinimumPieceLength,/*bAllowShift=*/true,Plan,BranchReason))
	{
		UE_LOG(LogTemp, Display, TEXT("Cutting: rejected ambiguous/open branch boundary on %s, segment %d: %s"),
			*GetNameSafe(SourceMesh->GetOwner()),Plan.HitSegment,*BranchReason);
		return false;
	}
	if (Plan.Shift!=0.0)
		UE_LOG(LogTemp, Display, TEXT("Cutting: plane on %s moved %.1f cm along segment %d (%s at the exact point)."),
			*GetNameSafe(SourceMesh->GetOwner()),Plan.Shift,Plan.HitSegment,*BranchReason);
	TArray<FProcMeshSection>& Selected=Plan.Selected;
	TArray<FProcMeshSection>& Remainder=Plan.Remainder;
	const FVector& PlaneLocal=Plan.PlaneLocal;
	const FVector& KeepLocal=Plan.KeepLocal;
	const FVector& KeepNormal=Plan.KeepNormal;
	const FVector& SlicePoint=Plan.PlaneWorld;
	const FTransform Transform=SourceMesh->GetComponentTransform();
	const int32 OriginalSections=SourceMesh->GetNumSections();
	UMaterialInterface* BarkMaterial=SourceMesh->GetMaterial(Plan.SectionIndex);
	UMaterialInterface* CapMaterial=CutFaceMaterial ? CutFaceMaterial.Get() : BarkMaterial;
	UProceduralMeshComponent* Preview=NewObject<UProceduralMeshComponent>(SourceMesh->GetOwner());
	Preview->bUseComplexAsSimpleCollision=false;
	Preview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Preview->SetVisibility(false);
	Preview->RegisterComponentWithWorld(World);
	Preview->SetWorldTransform(SourceMesh->GetComponentTransform());
	for (int32 S=0; S<OriginalSections; ++S)
	{
		Preview->SetProcMeshSection(S,Selected[S]);
		Preview->SetMaterial(S,SourceMesh->GetMaterial(S));
	}
	UProceduralMeshComponent* OtherHalf=nullptr;
	UKismetProceduralMeshLibrary::SliceProceduralMesh(Preview,SlicePoint,KeepNormal,
		true,OtherHalf,EProcMeshSliceCapOption::CreateNewSectionForCap,CapMaterial);
	if (!OtherHalf || !RestoreCapBoundary(Preview,OriginalSections,PlaneLocal,KeepLocal) ||
		!RestoreCapBoundary(OtherHalf,OtherHalf->GetNumSections()-1,PlaneLocal,KeepLocal))
	{
		if (OtherHalf) OtherHalf->DestroyComponent();
		Preview->DestroyComponent(); return false;
	}
	const FProcMeshSection* KeptCap=Preview->GetProcMeshSection(OriginalSections);
	const FProcMeshSection* OtherCap=OtherHalf ? OtherHalf->GetProcMeshSection(OtherHalf->GetNumSections()-1) : nullptr;
	const bool Valid=KeptCap && OtherCap && !KeptCap->ProcIndexBuffer.IsEmpty() && !OtherCap->ProcIndexBuffer.IsEmpty();
	if (!Valid)
	{
		if (OtherHalf) OtherHalf->DestroyComponent();
		Preview->DestroyComponent();
		return false;
	}
	ATOLCutFragment* Fragment=World->SpawnActor<ATOLCutFragment>(ATOLCutFragment::StaticClass(),SourceMesh->GetComponentTransform());
	if (!Fragment || !Fragment->CutData)
	{
		if (Fragment) Fragment->Destroy();
		OtherHalf->DestroyComponent(); Preview->DestroyComponent(); return false;
	}
	UTOLCutMeshData* FragmentData=Fragment->CutData;
	// Whoever cut it off gets the money when it is sold (until someone else carries it).
	FragmentData->SetLastHolder(Cast<APawn>(GetOwner()));
	FragmentData->Segments=SourceData->Segments;
	FragmentData->TreeData=SourceData->TreeData;
	FragmentData->ResistanceMultiplier=SourceData->ResistanceMultiplier;
	FragmentData->InheritBinding(SourceData,Fragment->CutMesh);
	TArray<FProcMeshSection> KeptGeometry=Remainder, DetachedGeometry;
	for (int32 S=0; S<Preview->GetNumSections(); ++S)
	{
		KeptGeometry.SetNum(FMath::Max(KeptGeometry.Num(),S+1));
		if (const FProcMeshSection* Section=Preview->GetProcMeshSection(S)) AppendSection(KeptGeometry[S],*Section);
	}
	for (int32 S=0; S<OtherHalf->GetNumSections(); ++S)
		if (const FProcMeshSection* Section=OtherHalf->GetProcMeshSection(S)) DetachedGeometry.Add(*Section);
	// Value is split by the volume ratio of the two pieces (CommitSplitValuation), so the total is conserved
	// whichever measure is used. The exact closed-solid measure is preferred; when slicer caps leave
	// micro-gaps it fails, and the tolerant measure takes over. A cut is never refused because of valuation
	// (that used to leave priced trees impossible to cut at some angles, every hit failing again).
	double KeptVolume=0,DetachedVolume=0; FString ValueError;
	bool bKeptExact=false,bDetachedExact=false;
	const bool CanValue=TOLCutValuation::MeasureBest(KeptGeometry,Transform,KeptVolume,ValueError,bKeptExact) &&
		TOLCutValuation::MeasureBest(DetachedGeometry,Transform,DetachedVolume,ValueError,bDetachedExact) &&
		KeptVolume>0 && DetachedVolume>0;
	if (CanValue && !(bKeptExact && bDetachedExact))
		UE_LOG(LogTemp, Display, TEXT("Cutting: approximate split volume on %s (kept %.4f m3, detached %.4f m3): %s"),
			*GetNameSafe(SourceMesh->GetOwner()),KeptVolume,DetachedVolume,*ValueError);
	if (!CanValue)
		UE_LOG(LogTemp, Warning, TEXT("Cutting: split of %s could not be valued (%s); pieces have no value."),
			*GetNameSafe(SourceMesh->GetOwner()),*ValueError);
	TArray<FTOLActiveCut> KeptCuts;
	for (const FTOLActiveCut& Active : SourceData->ActiveCuts)
	{
		// The plane also extends through untouched branches: migrate progress by
		// membership in the actual output surface, never by a global half-space test.
		if (DistanceToGeometry(DetachedGeometry,Active.LocalPlanePoint)+0.000001 <
			DistanceToGeometry(KeptGeometry,Active.LocalPlanePoint)) FragmentData->ActiveCuts.Add(Active);
		else KeptCuts.Add(Active);
	}
	for (int32 S=0; S<OtherHalf->GetNumSections(); ++S)
	{
		FProcMeshSection Section=*OtherHalf->GetProcMeshSection(S);
		Section.bEnableCollision=true; Section.bSectionVisible=true;
		Fragment->CutMesh->SetProcMeshSection(S,Section);
		Fragment->CutMesh->SetMaterial(S,OtherHalf->GetMaterial(S));
	}
	// Leaves follow the piece that keeps their branch: same surface-membership test as ActiveCuts,
	// never a half-space test (the plane extends through untouched branches).
	UTOLTreeLeafSubsystem::TransferLeaves(SourceMesh,Fragment->CutMesh,[&](const FVector& Local)
	{
		return DistanceToGeometry(DetachedGeometry,Local)+0.000001<DistanceToGeometry(KeptGeometry,Local);
	});
	const bool WasSimulating=SourceMesh->IsSimulatingPhysics();
	const FVector LinearVelocity=SourceMesh->GetPhysicsLinearVelocity();
	const FVector AngularVelocity=SourceMesh->GetPhysicsAngularVelocityInRadians();
	if (WasSimulating) SourceMesh->SetSimulatePhysics(false);
	for (int32 S=0; S<OriginalSections; ++S)
	{
		if (const FProcMeshSection* Kept=Preview->GetProcMeshSection(S)) AppendSection(Remainder[S],*Kept);
		SourceMesh->SetProcMeshSection(S,Remainder[S]);
	}
	FProcMeshSection Cap=*KeptCap; Cap.bEnableCollision=true; Cap.bSectionVisible=true;
	SourceMesh->SetProcMeshSection(OriginalSections,Cap);
	SourceMesh->SetMaterial(OriginalSections,CapMaterial);
	OtherHalf->DestroyComponent(); Preview->DestroyComponent();
	SourceData->MarkGeometryModified();
	if (CanValue)
	{
		// Commit the conserved budget only once both output meshes are committed.
		if (SourceData->UnitPricePerM3Minor==0 && SourceData->ValueMinor==0) SourceData->bValuationValid=true;
		SourceData->CommitSplitValuation(FragmentData,KeptVolume,DetachedVolume);
	}
	else
	{
		SourceData->bValuationValid=false; SourceData->VolumeM3=0; SourceData->ValuationMessage=ValueError;
		FragmentData->bValuationValid=false; FragmentData->ValuationMessage=ValueError;
	}
	RebuildConvexCollision(Fragment->CutMesh);
	if (!SourceMesh->bUseComplexAsSimpleCollision) RebuildConvexCollision(SourceMesh);
	ApplyPhysicalMass(Fragment->CutMesh,FragmentData);
	if (WasSimulating)
	{
		// A re-cut simulated piece keeps its old override otherwise.
		ApplyPhysicalMass(SourceMesh,SourceData);
		SourceMesh->SetSimulatePhysics(true);
		SourceMesh->SetPhysicsLinearVelocity(LinearVelocity);
		SourceMesh->SetPhysicsAngularVelocityInRadians(AngularVelocity);
	}
	Fragment->CutMesh->SetSimulatePhysics(true);
	Fragment->CutMesh->SetPhysicsLinearVelocity(LinearVelocity);
	Fragment->CutMesh->SetPhysicsAngularVelocityInRadians(AngularVelocity);
	SourceData->ActiveCuts=MoveTemp(KeptCuts);
	RefreshCutMarks(SourceMesh,SourceData,CutMarkMaterial);
	RefreshCutMarks(Fragment->CutMesh,FragmentData,CutMarkMaterial);
	// Multiplayer: both pieces changed shape; clients get new snapshots.
	SourceData->PublishNetGeometry();
	FragmentData->PublishNetGeometry();
	OutFragment = Fragment;
	UE_LOG(LogTemp, Display, TEXT("Cutting: split %s into %s; %d preserved segment axes; physics=%s; mass=%.1f kg"),
		*GetNameSafe(SourceMesh->GetOwner()),*Fragment->GetName(),SourceData->Segments.Num(),
		Fragment->CutMesh->IsSimulatingPhysics() ? TEXT("on") : TEXT("off"),Fragment->CutMesh->GetBodyInstance() ? Fragment->CutMesh->GetBodyInstance()->GetBodyMass() : 0.f);
	return true;
}

void UTOLCutTraceComponent::DrawCutDebug(const FVector& TraceStart, const FVector& TraceEnd, const FTOLCutTraceResult& Result) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// A valid contact can still reject a chop when the shared axe is broken.
	// Keep this separate from the green trace/plane, which only confirms targeting.
	const uint64 FeedbackKey = (uint64(GetUniqueID()) << 32) | 0x435554;
	if (GEngine) GEngine->RemoveOnScreenDebugMessage(FeedbackKey);
	if (GEngine) GEngine->RemoveOnScreenDebugMessage(FeedbackKey+1);
	const UStaticMeshComponent* StaticSource = Cast<UStaticMeshComponent>(Result.Hit.GetComponent());
	// ApplyTreeHit has already resolved table-driven profiles for this mesh.
	const bool bDormantTree = StaticSource && FindTreeProfileIndex(StaticSource->GetStaticMesh()) != INDEX_NONE;
	if (GEngine && bCutOnValidTrace && (Result.bValidTreeHit || bDormantTree))
	{
		const FTOLChopResult& Chop = LastChopResult;
		const FString State = Chop.bToolBroken
			? (Chop.bApplied ? TEXT("AXE BROKEN after this hit - equip/repair axe")
				: TEXT("AXE BROKEN - no progress; equip/repair axe"))
			: (Chop.bTreeCut ? TEXT("CUT COMPLETE") : (Chop.bApplied ? TEXT("CHOP APPLIED") : TEXT("CHOP REJECTED")));
		const FString Progress = Chop.bApplied
			? FString::Printf(TEXT("%.4f%%"), Chop.ProgressNormalized * 100.0) : TEXT("unchanged");
		const FString Message = FString::Printf(TEXT("%s\n%s\ngain %.4f | cut %s | axe %.2f (-%.2f)"),
			*GetNameSafe(Result.Hit.GetActor()), *State, Chop.ProgressGain,
			*Progress, Chop.DurabilityRemaining, Chop.DurabilityLoss);
		GEngine->AddOnScreenDebugMessage(FeedbackKey, FMath::Max(DebugDuration, 0.1f),
			Chop.bToolBroken ? FColor::Red : (Chop.bApplied ? FColor::Green : FColor::Yellow), Message);
		const AActor* ValueActor=Result.Hit.GetActor();
		if (const UTOLCutMeshData* Data=ValueActor ? ValueActor->FindComponentByClass<UTOLCutMeshData>() : nullptr)
		{
			FString ValueText=TEXT("Remaining: ")+Data->GetValueText().ToString();
			if (Chop.bTreeCut && LastCutFragment)
				if (const UTOLCutMeshData* Other=LastCutFragment->FindComponentByClass<UTOLCutMeshData>())
					ValueText+=TEXT("\nDetached: ")+Other->GetValueText().ToString();
			GEngine->AddOnScreenDebugMessage(FeedbackKey+1,FMath::Max(DebugDuration,0.1f),FColor::Yellow,ValueText);
		}
	}

	const FVector LineEnd = Result.Hit.bBlockingHit ? Result.Hit.ImpactPoint : TraceEnd;
	DrawDebugLine(World, TraceStart, LineEnd, Result.bValidTreeHit ? FColor::Green : FColor::Red,
		false, DebugDuration, 0, 2.0f);
	if (!Result.Hit.bBlockingHit)
	{
		return;
	}

	DrawDebugSphere(World, Result.Hit.ImpactPoint, 8.0f, 12, FColor::Yellow, false, DebugDuration);
	if (!Result.bValidTreeHit)
	{
		return;
	}

	const FVector Center = Result.WorldPlanePoint;
	const FVector Normal = Result.WorldPlaneNormal;
	const FMatrix PlaneBasis = FRotationMatrix::MakeFromZ(Normal);
	const FVector PlaneX = PlaneBasis.GetUnitAxis(EAxis::X) * 55.0;
	const FVector PlaneY = PlaneBasis.GetUnitAxis(EAxis::Y) * 55.0;
	DrawDebugLine(World, Center - PlaneX, Center + PlaneX, FColor::Cyan, false, DebugDuration, 0, 2.0f);
	DrawDebugLine(World, Center - PlaneY, Center + PlaneY, FColor::Cyan, false, DebugDuration, 0, 2.0f);
	DrawDebugDirectionalArrow(World, Center, Center + Normal * 75.0, 16.0f,
		FColor::Blue, false, DebugDuration, 0, 2.0f);
}

