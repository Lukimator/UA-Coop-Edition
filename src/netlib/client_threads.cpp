#include "zndNet.h"
#include "../log.h"
#include "../netdiag.h"

namespace ZNDNet
{

int ZNDClient::_RecvThread(void *data)
{
    ZNDClient *_this = (ZNDClient *)data;

    UDPpacket *inpkt[ZNDNET_TUNE_MAXPKTS + 1];

    if (_this)
    {
        for (int i = 0; i < ZNDNET_TUNE_MAXPKTS; i++)
        {
            inpkt[i] = new UDPpacket;
            inpkt[i]->data = new uint8_t[ZNDNET_BUFF_SIZE];
            inpkt[i]->maxlen = ZNDNET_BUFF_SIZE;
            inpkt[i]->channel = -1;
        }

        inpkt[ZNDNET_TUNE_MAXPKTS] = NULL;

        while (!_this->threadsEnd)
        {
            int numrecv = SDLNet_UDP_RecvV(_this->sock, inpkt);

            if (numrecv > 0)
            {
                for(int i = 0; i < numrecv; i++)
                {
                    //InRawPkt *pkt = new InRawPkt(inpkt[i]);
                    //_this->Recv_PushInRaw(pkt);
                    if ( IPCMP(inpkt[i]->address, _this->cServAddress) )
                    {
                        NetDiag::C.bytesIn += inpkt[i]->len;
                        NetDiag::C.pktsIn++;
                        _this->Recv_PushInRaw( new InRawPkt(inpkt[i]) );
                    }
                }

                SDL_Delay( ZNDNET_TUNE_MAXDELAY - ( ZNDNET_TUNE_MAXDELAY * numrecv / ZNDNET_TUNE_MAXPKTS ) );
            }
            else
                SDL_Delay(ZNDNET_TUNE_MAXDELAY);
        }

        for (int i = 0; i < ZNDNET_TUNE_MAXPKTS; i++)
        {
            delete[] inpkt[i]->data;
            delete inpkt[i];
        }
    }

    return 0;
}


int ZNDClient::_SendThread(void *data)
{
    ZNDClient *_this = (ZNDClient *)data;

    uint32_t loop = 1;
    bool lastloop = false;
    UDPpacket pkt;

    if (_this)
    {
        std::vector<uint8_t> sendBuffer(ZNDNET_BUFF_SIZE);
        std::vector<uint32_t> syncThings(ZNDNET_USER_SCHNLS + 1, 0); // +extra channel for incorrect channels

        pkt.data = sendBuffer.data();
        pkt.maxlen = ZNDNET_BUFF_SIZE;
        pkt.channel = -1;

        while (!_this->threadsEnd || !lastloop)
        {
            if (_this->threadsEnd)
                lastloop = true;

            if (SDL_LockMutex(_this->sendModifyMutex) == 0)
            {
                SendingList::iterator it = _this->sendPktList.begin();
                size_t sendedBytes = 0;

                while(it != _this->sendPktList.end() && (!_this->threadsEnd || lastloop))
                {
                    if (sendedBytes >= ZNDNET_TUNE_SEND_MAXDATA)
                    {
                        sendedBytes = 0;
                        SDL_Delay(ZNDNET_TUNE_SEND_DELAY);
                    }

                    SendingData* dta = (*it);

                    if (lastloop) //Skip not system packets
                    {
                        if (!(dta->flags & PKT_FLAG_SYSTEM))
                        {
                            it++;
                            continue;
                        }
                    }

                    if (dta->flags & PKT_FLAG_SYSTEM)
                    {
                        if ( PrepareOutPacket(*dta, pkt) == 1 )
                        {
                            sendedBytes += pkt.len;
                            SDLNet_UDP_Send(_this->sock, -1, &pkt);
                            NetDiag::C.bytesOut += pkt.len; NetDiag::C.pktsOut++;
                        }

                        if ( SDL_LockMutex(_this->sendPktListMutex) == 0 )
                        {
                            delete dta;
                            it = _this->sendPktList.erase(it);
                            SDL_UnlockMutex(_this->sendPktListMutex);
                        }
                    }
                    else
                    {
                        uint32_t syncID = dta->uchnl;

                        if (syncID == PKT_CHNL_NOT_SET || syncID > ZNDNET_USER_SCHNLS)
                            syncID = ZNDNET_USER_SCHNLS;

                        bool async = (dta->schnl == PKT_NO_CHANNEL) || (dta->flags & PKT_FLAG_ASYNC);

                        if ( async || syncThings[ syncID ] != loop )
                        {
                            if (!async)
                                syncThings[ syncID ] = loop; // Mark this channel has sent data on this loop

                            uint8_t res = PrepareOutPacket(*dta, pkt);

                            if ( res != 0 )
                            {
                                sendedBytes += pkt.len;
                                SDLNet_UDP_Send(_this->sock, -1, &pkt);
                            NetDiag::C.bytesOut += pkt.len; NetDiag::C.pktsOut++;

                                if (res == 1) //All data send
                                {
                                    if ( SDL_LockMutex(_this->sendPktListMutex) == 0 )
                                    {
                                        it = _this->sendPktList.erase(it);
                                        SDL_UnlockMutex(_this->sendPktListMutex);
                                    }

                                    if (dta->flags & PKT_FLAG_GARANT)
                                    {
                                        if (dta->tr_cnt)
                                        {
                                            dta->sentAt = _this->ttime.GetTicks(); dta->timeout = dta->sentAt + dta->ConfirmWait();

                                            if ( SDL_LockMutex(_this->confirmQueueMutex) == 0 )
                                            {
                                                _this->confirmQueue.push_back(dta);
                                                SDL_UnlockMutex(_this->confirmQueueMutex);
                                            }
                                        }
                                        else
                                        {
                                            log_netlog("NETDBG: seq %u (%d bytes) GIVEN UP: not acknowledged after all the attempts\n", dta->addr.seq, (int)dta->pdata->size());
                                            NetDiag::C.lostPkts++;
                                            delete dta;
                                        }
                                    }
                                    else
                                        delete dta;
                                }
                                else // Not all data was send, keep it for next loop
                                {
                                    it++;
                                }
                            }
                            else
                            {
                                if ( SDL_LockMutex(_this->sendPktListMutex)  == 0 )
                                {
                                    it = _this->sendPktList.erase(it);
                                    SDL_UnlockMutex(_this->sendPktListMutex);

                                    delete dta;
                                }
                            }
                        }
                        else
                            it++;

                    }
                }

                SDL_UnlockMutex(_this->sendModifyMutex);
            }

            loop++;

            if (_this->sendPktList.size())
            {
                if ( _this->sendPktList.size() > ZNDNET_TUNE_MAXPKTS)
                    SDL_Delay( 0 );
                else
                    SDL_Delay( ZNDNET_TUNE_MAXDELAY - (ZNDNET_TUNE_MAXDELAY * _this->sendPktList.size() / ZNDNET_TUNE_MAXPKTS));
            }
            else
                SDL_Delay(ZNDNET_TUNE_MAXDELAY);
        }
    }

    return 0;
}



int ZNDClient::_UpdateThread(void *data)
{
    ZNDClient *_this = (ZNDClient *)data;

    while (!_this->threadsEnd)
    {
        uint32_t pktsRecv = 0;

        if (SDL_LockMutex(_this->eSyncMutex) == 0)
        {
            uint64_t forceBrake = _this->ttime.GetTicks() + TIMEOUT_CLI_RECV_MAX;
            while (_this->ttime.GetTicks() < forceBrake)
            {
                InRawPkt *ipkt = _this->Recv_PopInRaw();
                if (!ipkt)
                    break; // If no more packets -> do another things

                pktsRecv++;
                // COOP: anything from the host says it is alive, not only its ping every 5 s
                if ( _this->cME.status != NetUser::STATUS_CONNECTING )
                    _this->cTimeOut = _this->ttime.GetTicks() + TIMEOUT_USER;

                Pkt * pkt = _this->Recv_PreparePacket(ipkt);
                if (pkt)
                {
                    if (pkt->flags & PKT_FLAG_SYSTEM)
                    {
                        _this->ProcessSystemPkt(pkt);
                    }
                    else
                    {
                        if (pkt->flags & PKT_FLAG_GARANT)
                            _this->SendDelivered(pkt->seqid, pkt->addr);

                        _this->DbgCheckOrder(pkt->addr, pkt->seqid);

                        // COOP: a resent copy of a packet the game already has (lost DELIVERED)
                        if ( !(pkt->flags & PKT_FLAG_GARANT) || !_this->AlreadyDelivered(pkt->addr, pkt->seqid) )
                            _this->ProcessRegularPkt(pkt);
                    }

                    delete pkt;
                }
            }

            _this->InterprocessUpdate();

            SDL_UnlockMutex(_this->eSyncMutex);
        }

        if (pktsRecv > ZNDNET_TUNE_MAXPKTS)
            SDL_Delay(1);
        else
            SDL_Delay(1 + ZNDNET_TUNE_MAXDELAY - ZNDNET_TUNE_MAXDELAY * pktsRecv / ZNDNET_TUNE_MAXPKTS);

    }

    SDL_WaitThread(_this->recvThread, NULL);
    SDL_WaitThread(_this->sendThread, NULL);

    _this->recvThread = NULL;
    _this->sendThread = NULL;

    _this->cME.status = NetUser::STATUS_DISCONNECTED;

    _this->Send_Clear();
    _this->Confirm_Clear();
    _this->Pending_Clear();
    _this->Recv_Clear();

    SDLNet_UDP_Close(_this->sock);

    return 0;
}

}
