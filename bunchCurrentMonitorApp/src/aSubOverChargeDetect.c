//This routins are executed by the aSub record
//calculate overcharge
//
//M. Dach  03/26/2022

#include <stdio.h>
#include <stdlib.h>  
#include <dbDefs.h>
#include <epicsTypes.h>
#include <registryFunction.h>
#include <subRecord.h>
#include <aSubRecord.h>
#include <epicsExport.h>


#define DEBUG  
#ifdef DEBUG
#define DEBUG_PRINT printf
#else
#define DEBUG_PRINT(...)
#endif

static unsigned int uiNumberOfOverchargeTurns=0;
static unsigned int uiPreviousBucketNumber=0;

static long overChargeDetectInit(aSubRecord *pRec)
{
    DEBUG_PRINT("Record %s called overChargeDetectInit(%p)\n",
               pRec->name, (void*) pRec);
    uiNumberOfOverchargeTurns=0;
    return 0;
}

/*
        field(INAM,"overChargeDetectInit")
        field(SNAM,"overChargeDetectProcess")

        field(INPA,"$(P)$(R)BunchQ") #waveform from BCM
        field(FTA,"FLOAT")
        field(NOA,"$(P)$(R)BunchQ.NELM") #328 bunches

        field(INPB,"$(P)$(R)BunchQ.NELM") #Number of elem
        field(FTB,"DOUBLE")
        field(NOB,"1")

        field(INPC,"$(P)$(R)OverChargeLimit") #Over charge Limit
        field(FTC,"DOUBLE")
        field(NOC,"1")

        field(INPD,"1") #1 Debug on : 0 Debug off
        field(FTD,"DOUBLE")
        field(NOD,"1")

        field(OUTA,"$(P)$(R)OverChargeQ PP")
        field(FTVA,"DOUBLE")
        field(NOVA,"1")

        field(OUTB,"$(P)$(R)OverChargeBucketNr PP")
        field(FTVB,"DOUBLE")
        field(NOVB,"1")


*/


static long overChargeDetectProcess(aSubRecord *pRec)
{
   epicsFloat32 *pfWF=NULL; //waveform with 328 elements
   short         sDebug=0;
   unsigned int  uiWfSize=0;
   epicsFloat64  dChargeLimit=0;
   epicsFloat64  dChargeMax=0;
   unsigned int  uiBucketNr=0;
   short         sAlgFlagOn=0;
   unsigned int  uiNumberOfOverchargeTurnsLimit=0;

   unsigned int uiX=0;      //index
   //unsigned int uiY=0;      //index
   

   pfWF                           = (epicsFloat32 *) pRec->a;
   uiWfSize                       = (unsigned int) *(epicsFloat64 *) pRec->b;
   dChargeLimit                   =  *(epicsFloat64 *) pRec->c;
   sDebug                         = (short)        *(epicsFloat64 *) pRec->d;   
   sAlgFlagOn                     = (short)        *(epicsFloat64 *) pRec->e;
   uiNumberOfOverchargeTurnsLimit = (unsigned int) *(epicsFloat64 *) pRec->f;

   if(sAlgFlagOn){
     //Sanity check
     if(!uiWfSize)
       uiWfSize=328;

     //Sanity check end

     if(sDebug)
      printf("Record %s called overChargeDetectProcess(%p) Wf size %d OverCharge Limit %f\n",
               pRec->name, (void*) pRec, uiWfSize, dChargeLimit);

     if(!uiNumberOfOverchargeTurns){
        uiPreviousBucketNumber=0;
        dChargeMax=pfWF[0]; // init dCharge
        uiBucketNr=0;       // init uiBucketNr
        //search for max charge
        for( uiX=0; uiX<uiWfSize; uiX++ ){ //0 - 328
          if(pfWF[uiX]>dChargeMax){
  	    dChargeMax=pfWF[uiX];
            uiBucketNr=uiX;
          }
        }
      }else{
         dChargeMax=pfWF[uiPreviousBucketNumber];
         uiBucketNr=uiPreviousBucketNumber;
      }
  
     if(dChargeMax>dChargeLimit){
       uiNumberOfOverchargeTurns++;
       uiPreviousBucketNumber=uiBucketNr;
     }
     else
       uiNumberOfOverchargeTurns=0;

    }//if(sAlgFlagOn)
    else
      uiNumberOfOverchargeTurns=0;

   
   if(uiNumberOfOverchargeTurns>=uiNumberOfOverchargeTurnsLimit){
      uiNumberOfOverchargeTurns=uiNumberOfOverchargeTurnsLimit;
     *(epicsFloat64 *) pRec->vala = dChargeMax;       //Over charge 
     *(epicsFloat64 *) pRec->valb = uiBucketNr+1;     //Bucket number (numbering starts with 1
   }
   else{
     *(epicsFloat64 *) pRec->vala = -1;
     *(epicsFloat64 *) pRec->valb = -1;
   }
   *(epicsFloat64 *) pRec->valc = sAlgFlagOn;
   *(epicsFloat64 *) pRec->vald = uiNumberOfOverchargeTurns;
   if(sDebug)
      printf("Max charge %f Bucke Nr %d sAlgFlagOn %d uiNumberOfOverchargeTurns %d\n",*(epicsFloat64 *) pRec->vala,(int) *(epicsFloat64 *) pRec->valb, (int) *(epicsFloat64 *) pRec->valc, (int) *(epicsFloat64 *) pRec->vald);

    return 0;
}

epicsRegisterFunction(overChargeDetectInit);
epicsRegisterFunction(overChargeDetectProcess);
