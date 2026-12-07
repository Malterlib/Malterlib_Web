// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/ActorSubscription>
#include <Mib/Concurrency/LogError>

#include "Malterlib_Web_WebSocket.h"
#include "Malterlib_Web_WebSocketServerActor_Internal.h"
#include "Malterlib_Web_WebSocketServerActor_Internal_Listen.h"

#include <Mib/Network/Sockets/TCP>

namespace NMib::NWeb
{
	using namespace NWebSocket;
	CWebSocketServerActor::CWebSocketServerActor(CWebsocketSettings const &_DefaultSettings)
		: mp_pInternal(fg_Construct(this, _DefaultSettings))
	{
	}

	CWebSocketServerActor::~CWebSocketServerActor()
	{
	}

	void CWebSocketServerActor::f_SetDefaultMaxMessageSize(umint _MaxMessageSize)
	{
		DMibRequire(mp_pInternal->m_ListenSockets.f_IsEmpty());
		mp_pInternal->m_DefaultSettings.m_MaxMessageSize = _MaxMessageSize;
	}

	// The accepted-frame limit must accommodate the other endpoint's fragmentation size.
	void CWebSocketServerActor::f_SetDefaultFragmentationSize(umint _FragmentationSize, umint _MaxFragmentSize)
	{
		DMibRequire(mp_pInternal->m_ListenSockets.f_IsEmpty());
		mp_pInternal->m_DefaultSettings.m_FragmentationSize = _FragmentationSize;
		mp_pInternal->m_DefaultSettings.m_MaxFragmentSize = _MaxFragmentSize;
	}

	void CWebSocketServerActor::f_SetDefaultTimeout(fp64 _Timeout)
	{
		DMibRequire(mp_pInternal->m_ListenSockets.f_IsEmpty());
		mp_pInternal->m_DefaultSettings.m_Timeout = _Timeout;
	}

#if DMibConfig_Tests_Enable
	void CWebSocketServerActor::f_Debug_SetBroken(bool _bBroken)
	{
		mp_pInternal->m_bBroken = _bBroken;
	}
#endif

	CWebSocketServerActor::CInternal::CInternal(CWebSocketServerActor *_pThis, CWebsocketSettings const &_DefaultSettings)
		: m_pThis(_pThis)
		, m_DefaultSettings(_DefaultSettings)
	{
	}

	void CWebSocketServerActor::CInternal::f_Clear()
	{
		m_ListenSockets.f_Clear();
		m_fOnNewConnection.f_Clear();
		m_fOnFailedConnection.f_Clear();
	}

	auto CWebSocketServerActor::f_StartListenAddress
		(
			NContainer::TCVector<NNetwork::CNetAddress> _AddressesToListenTo
			, NMib::NNetwork::ENetFlag _ListenFlags
			, NConcurrency::TCActorFunctorWeak<NConcurrency::TCFuture<void> (CWebSocketNewServerConnection _Connection)> _fNewConnection
			, NConcurrency::TCActorFunctorWeak<NConcurrency::TCFuture<void> (CWebSocketActor::CConnectionInfo _ConnectionInfo)> _fFailedConnection
			, CWebSocketListenSocketFactory _SocketFactory
		)
		-> NConcurrency::TCFuture<CListenResult>
	{
		CWebSocketListenSocketFactory SocketFactory = fg_Move(_SocketFactory);

		if (!mp_pInternal->m_ListenSockets.f_IsEmpty())
			co_return DMibErrorInstance("Socket server is already listening");

		mp_pInternal->f_Clear();

		auto Cleanup = g_OnScopeExit / [&]
			{
				mp_pInternal->f_Clear();
			}
		;

		auto CaptureScope = co_await NConcurrency::g_CaptureExceptions;

		mp_pInternal->m_fOnNewConnection = fg_Move(_fNewConnection);
		mp_pInternal->m_fOnFailedConnection = fg_Move(_fFailedConnection);

		CListenResult ListenResults;

		ListenResults.m_Subscription = NConcurrency::g_ActorSubscription / [this]() -> NConcurrency::TCFuture<void>
			{
				auto &Internal = *mp_pInternal;

				NConcurrency::TCFutureVector<void> DestroyResults;
				fg_Move(Internal.m_fOnNewConnection).f_Destroy() > DestroyResults;
				fg_Move(Internal.m_fOnFailedConnection).f_Destroy() > DestroyResults;

				co_await fg_AllDoneWrapped(DestroyResults);

				co_return {};
			}
		;

		NConcurrency::TCFutureVector<void> SetSocketResults;
		{
			umint nListenTo = _AddressesToListenTo.f_GetLen();

			mp_pInternal->m_ListenSockets.f_SetLen(nListenTo);

			for (umint iAddress = 0; iAddress < nListenTo; ++iAddress)
			{
				NNetwork::CNetAddress &Address = _AddressesToListenTo[iAddress];

				NConcurrency::TCActor<CListenActor> &ListenActor = mp_pInternal->m_ListenSockets[iAddress];

				auto Settings = mp_pInternal->m_DefaultSettings;

				if (!mp_pInternal->m_DefaultSettings.m_bTimeoutForUnixSockets && Address.f_GetType() == NNetwork::ENetAddressType_Unix)
					Settings.m_Timeout = 0.0;

				NStorage::TCUniquePointer<NNetwork::ICSocket> pListenSocket;
				if (SocketFactory.f_HasSelector())
				{
					NWeb::CWebSocketListenAddressConfig AddressConfig = SocketFactory.f_GetConfig(iAddress, Address);

					Settings.m_bAllowUnmaskedFrames = AddressConfig.m_bAllowUnmaskedFrames;
					Settings.m_bNegotiateUnmaskedFrames = AddressConfig.m_bNegotiateUnmaskedFrames;
					if (AddressConfig.m_FragmentationSize)
						Settings.m_FragmentationSize = AddressConfig.m_FragmentationSize;
					if (AddressConfig.m_MaxFragmentSize)
						Settings.m_MaxFragmentSize = AddressConfig.m_MaxFragmentSize;
					// Clamp the 64-bit setting before conversion to the process's bounded memory-sized window.
					if (AddressConfig.m_SendWindowBytes)
						Settings.m_SendWindowBytes = (umint)fg_Min(AddressConfig.m_SendWindowBytes, uint64(TCLimitsInt<umint>::mc_Max));

					NNetwork::FVirtualSocketFactory fAddressFactory = fg_Move(AddressConfig.m_fFactory);
					if (!fAddressFactory)
						fAddressFactory = NNetwork::CSocket_TCP::fs_GetFactory();

					pListenSocket = fAddressFactory("");
				}
				else
				{
					// Retain one factory instance; copying TCFunction would reset its captured state for each address.
					if (!SocketFactory.m_fFactory)
						SocketFactory.m_fFactory = NNetwork::CSocket_TCP::fs_GetFactory();

					pListenSocket = SocketFactory.m_fFactory("");
				}

				// Set before listening so accepted sockets inherit the configured buffers.
				pListenSocket->f_SetSendWindow(Settings.f_GetSendWindowBytes(), Settings.m_SendWindowBytes != 0);

				ListenActor = f_ConcurrencyManager().f_ConstructActor(fg_Construct<CListenActor>(fg_ThisActor(this), fg_Move(Settings)));

				// Seed the listen actor on its socket's loop queue so the first accept runs locally.
				auto Binding = f_ConcurrencyManager().f_PickIoLoopBinding(CWebSocketActor::mc_Priority);
				if (Binding.m_pLoop)
					ListenActor->f_SetInitialQueue(Binding.m_iQueue);

				NConcurrency::TCWeakActor<CListenActor> WeakListenActor = ListenActor;
				NException::CDisableExceptionTraceScope DisableExceptionTrace;
				NConcurrency::CIoLoopCreateScope IoLoopScope(Binding);
				pListenSocket->f_Listen
					(
						Address
						, [WeakListenActor](NNetwork::ENetTCPState _StateAdded)
						{
							auto ListenActor = WeakListenActor.f_Lock();
							if (!ListenActor)
								return;
							ListenActor.f_Bind<&CListenActor::f_StateAdded>(_StateAdded).f_DiscardResult();
						}
						, _ListenFlags
					)
				;

				ListenResults.m_ListenPorts.f_Insert(pListenSocket->f_GetListenPort());

				ListenActor(&CListenActor::f_SetSocket, fg_Move(pListenSocket)) > SetSocketResults;
			}
		}

		co_await fg_AllDone(SetSocketResults);

		Cleanup.f_Clear();

		co_return fg_Move(ListenResults);
	}

	auto CWebSocketServerActor::f_StartListen
		(
			uint16 _StartListen
			, uint16 _nListen
			, NMib::NNetwork::ENetFlag _ListenFlags
			, NConcurrency::TCActorFunctorWeak<NConcurrency::TCFuture<void> (CWebSocketNewServerConnection _Connection)> _fNewConnection
			, NConcurrency::TCActorFunctorWeak<NConcurrency::TCFuture<void> (CWebSocketActor::CConnectionInfo _ConnectionInfo)> _fFailedConnection
			, NNetwork::FVirtualSocketFactory _fSocketFactory
		)
		-> NConcurrency::TCFuture<CListenResult>
	{
		NContainer::TCVector<NNetwork::CNetAddress> AddressesToListenTo;
		for (umint iListen = 0; iListen < _nListen; ++iListen)
		{
			NNetwork::CNetAddressTCPv4 AnyAddress;
			AnyAddress.m_Port = _StartListen + iListen;
			NNetwork::CNetAddress Address;
			Address.f_Set(AnyAddress);
			AddressesToListenTo.f_Insert(fg_Move(Address));
		}
		return f_StartListenAddress(fg_Move(AddressesToListenTo), _ListenFlags, fg_Move(_fNewConnection), fg_Move(_fFailedConnection), fg_Move(_fSocketFactory));
	}

	NConcurrency::TCFuture<void> CWebSocketServerActor::fp_Destroy()
	{
		auto &Internal = *mp_pInternal;

		NConcurrency::CLogError LogError("WebSocketServer");

		NConcurrency::TCFutureVector<void> Results;
		for (auto &ListenSocket : Internal.m_ListenSockets)
			fg_Move(ListenSocket).f_Destroy() > Results;

		for (auto &Connection : Internal.m_Subscriptions)
		{
			if (Connection)
				Connection->f_Destroy() > Results;
		}

		Internal.m_Subscriptions.f_Clear();

		fg_Move(Internal.m_fOnNewConnection).f_Destroy() > Results;
		fg_Move(Internal.m_fOnFailedConnection).f_Destroy() > Results;

		co_await fg_AllDone(Results).f_Wrap() > LogError.f_Warning("Failed to destroy web socket server");

		co_return {};
	}

	void CWebSocketServerActor::fp_AddConnection(NConcurrency::TCActor<CWebSocketActor> &&_Connection)
	{
		if (f_IsDestroyed() || mp_pInternal->m_bBroken)
			return;

		auto pSubscription = &mp_pInternal->m_Subscriptions.f_Insert();
		NStorage::TCSharedPointer<NAtomic::TCAtomic<bool>> pHandled = fg_Construct(false);
		_Connection
			(
				&CWebSocketActor::fp_OnFinishServerConnection
				, NConcurrency::g_ActorFunctorWeak / [this, _Connection, pHandled, pSubscription, AllowDestroy = NConcurrency::g_AllowWrongThreadDestroy]
				(CWebSocketActor::EFinishConnectionResult _Result, CWebSocketActor::CConnectionInfo _ConnectionInfo) mutable -> NConcurrency::TCFuture<void>
				{
					if (*pHandled || f_IsDestroyed())
						co_return {};

					switch (_Result)
					{
					case CWebSocketActor::EFinishConnectionResult_Error:
						{
							if (mp_pInternal->m_fOnFailedConnection)
								mp_pInternal->m_fOnFailedConnection.f_CallDiscard(fg_Move(_ConnectionInfo));
							// NOLINTNEXTLINE(malterlib-coroutine-actor-reference): Removed only by this closure after setting *pHandled and by fp_Destroy when destroyed, both tested first
							pSubscription->f_Clear();
						}
						break;
					case CWebSocketActor::EFinishConnectionResult_Success:
						{
							auto Protocols = _ConnectionInfo.m_Protocols;
							CWebSocketNewServerConnection Connection(fg_Move(_ConnectionInfo), fg_Move(Protocols), _Connection);
							if (mp_pInternal->m_fOnNewConnection)
								mp_pInternal->m_fOnNewConnection.f_CallDiscard(fg_Move(Connection));
							pSubscription->f_Clear();
						}
						break;
					default: DMibPDebugBreak; break;
					}

					*pHandled = true;
					mp_pInternal->m_Subscriptions.f_Remove(*pSubscription);

					co_return {};
				}
			)
			> [this, pSubscription, pHandled](NConcurrency::TCAsyncResult<NConcurrency::CActorSubscription> &&_Result)
			{
				if (!*pHandled && !f_IsDestroyed())
					*pSubscription = fg_Move(*_Result);
			}
		;
	}
}
