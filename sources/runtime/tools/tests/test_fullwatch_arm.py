"""Actual optimized ARM: Full Watch, four priorities and shared scan extras."""
from pathlib import Path
import struct,ast
from harness import *
get8=lambda n:u.mem_read(addr(n),1)[0]
freqs={};tunes=[]
for ch in range(MR_MAX):struct.pack_into('<I',flash,CH_BASE+ch*16,14500000+ch*2500)
stub('SETTINGS_FetchChannelFrequency',lambda ch,*a:ret(freqs.get(ch,14500000+ch*2500)))
stub('RADIO_LoadChannel',lambda *a:ret())
for n in ['RADIO_SetupRegisters','RADIO_ConfigureChannel','RADIO_SelectVfos','SETTINGS_SaveVfoIndices','ST7565_BlitFullScreen','SYSTEM_DelayMs','GPIO_DisableAudioPath','GPIO_EnableAudioPath','BK4819_WriteRegister','BK4819_ToggleGpioOut','BACKLIGHT_TurnOn','BACKLIGHT_Update','BEEP_Play']:
 stub(n,lambda *a:ret())
stub('BK4819_ReadRegister',lambda *a:ret(0))
for i,ch in enumerate([10,11]):
 attrs[ch]=0;call('RADIO_InitInfo',eep+vfooff+i*vfosize,ch,14500000+ch*2500);put16(eep+i*2,ch)
for n in ['gTxVfo','gRxVfo','gCurrentVfo']:put32(addr(n),eep+vfooff)
put8(eep+txindex,0);put8(eep+rxmode,2);put8(addr('gScreenToDisplay'),0);put32(addr('gCurrentFunction'),0)
for ch in [50,51,52,53]:attrs[ch]=0
for count in range(5):
 for i in range(4):put16(eep+prio+2*i,50+i if i<count else MR_MAX)
 call('APP_FullWatchReset');call('FullWatchInitialize')
 assert get8('gFullWatchBackgroundCount')==count
 seen=[]
 for _ in range(count+2):
  call('DualVfoAlternate');seen.append(struct.unpack('<H',u.mem_read(get32(addr('gRxVfo'))+save,2))[0])
  assert struct.unpack('<H',u.mem_read(addr('gDualVfoCountdown_10ms'),2))[0]==10
 assert sorted(seen)==sorted([10,11]+list(range(50,50+count))),seen
print('PASS actual 100-ms cycle: A/B plus zero to four priorities, each visited once')
# Priorities already displayed remain valid; duplicate priority slots are ignored.
for vals,want in [([10,11,52,53],4),([50,50,52,52],2),([MR_MAX]*4,0)]:
 for i,ch in enumerate(vals):put16(eep+prio+2*i,ch)
 call('APP_FullWatchReset');call('FullWatchInitialize');assert get8('gFullWatchBackgroundCount')==want
# The mode action must enter OW while still in Dual (initialization precedes mode change).
for i in range(4):put16(eep+prio+2*i,50+i)
call('APP_FullWatchReset');put8(eep+rxmode,1)
stub('INPUTBOX_FrequencyIsActive',lambda *a:ret(0))
call('ACTION_SingleDuo');assert get8('gFullWatchBackgroundCount')==4 and u.mem_read(eep+rxmode,1)==b'\x02'
print('PASS mode selection from Dual; assigned A/B priorities and duplicate rejection')
# F+1..4 use the same native setter and toggle the same saved values.
put16(eep+vfooff+save,10);put32(addr('gTxVfo'),eep+vfooff)
for i in range(4):
 for j in range(4):put16(eep+prio+j*2,MR_MAX)
 put8(addr('gWasFKeyPressed'),1);call('MAIN_ProcessKeys',i+1,0,0)
 assert struct.unpack('<H',u.mem_read(eep+prio+i*2,2))[0]==10
 put8(addr('gWasFKeyPressed'),1);call('MAIN_ProcessKeys',i+1,0,0)
 assert struct.unpack('<H',u.mem_read(eep+prio+i*2,2))[0]==MR_MAX
 assert not get8('native_depth')
print('PASS F+1/F+2/F+3/F+4 toggle corresponding priority and return before deferred saves')
# Actual four-bubble layout, including four-digit IDs and mixed widths.
labels=[];bubbles=[]
def label(p,x,y,*a):labels.append(bytes(u.mem_read(p,20)).split(b'\0')[0]);ret()
def bubble(p,x,line,status):
 text=bytes(u.mem_read(p,5)).split(b'\0')[0];end=struct.unpack('<I',u.mem_read(u.reg_read(UC_ARM_REG_SP)+4,4))[0]
 # Fifth/sixth arguments are at SP / SP+4.
 bubbles.append((text,x-2,end));ret()
stub('GUI_DisplaySmallest',label);stub('GUI_DisplaySmallestInverse',bubble)
# Falcon 1K has no four-digit priority (its last user channel is 994).
for vals in [[50,51,52,53]]+([[990,991,992,993],[50,990,52,993]] if K1 else [[1000,2000,3000,4000],[50,1000,52,4000]]):
 for ch in vals:attrs[ch]=0
 for i,ch in enumerate(vals):put16(eep+prio+2*i,ch)
 call('APP_FullWatchReset');call('FullWatchInitialize');labels.clear();bubbles.clear()
 assert call('APP_NativeBegin',5);call('UI_MAIN_DrawFullWatchPriorities');call('APP_NativeEnd')
 four_digits=any(ch>=999 for ch in vals)
 assert (b'<<F WATCH>>' if four_digits else b'<< F WATCH >>') in labels,(vals,labels)
 assert len(bubbles)==4,bubbles
 pairs=sorted(bubbles,key=lambda x:x[1]);assert all(0<=start<=end<128 for _,start,end in pairs),pairs
 assert pairs[1][1]-pairs[0][2]-1==2 and pairs[3][1]-pairs[2][2]-1==2,pairs
print('PASS << F WATCH >>, tight <<F WATCH>> only for four-digit bubbles; four bubbles inside LCD, two blank pixels between neighbours')
# Hiding an inner priority bubble must not leave a hole beside F WATCH.
for hidden in [50,51,52,53]:
 for i,ch in enumerate([50,51,52,53]):put16(eep+prio+2*i,ch)
 put16(eep,hidden);put16(eep+2,11)
 call('APP_FullWatchReset');call('FullWatchInitialize');labels.clear();bubbles.clear()
 assert call('APP_NativeBegin',5);call('UI_MAIN_DrawFullWatchPriorities');call('APP_NativeEnd')
 pairs=sorted(bubbles,key=lambda x:x[1]);assert len(pairs)==3,pairs
 left=[b for b in pairs if b[1]<38];right=[b for b in pairs if b[1]>88]
 assert left[-1][2]==33 and right[0][1]==93,(hidden,pairs)
put16(eep,10)
print('PASS hidden priority bubble: visible neighbours pack against each F WATCH arrow')

# The real F+EXIT dispatcher must toggle Monitor once, and preserve editor exit.
monitor_events=[]
stub('MonitorAdd',lambda *a:(monitor_events.append(1),ret(1)))
stub('MonitorRemove',lambda *a:(monitor_events.append(1),ret(1)))
put8(addr('gWasFKeyPressed'),1);call('ProcessKey',13,1,0);call('ProcessKey',13,0,0)
assert monitor_events==[1],(monitor_events,get8('gWasFKeyPressed'))
put8(addr('frequencyInputIndex'),1);put8(addr('gWasFKeyPressed'),1);stub('INPUTBOX_FrequencyIsActive',lambda *a:ret(1))
stub('INPUTBOX_FrequencyUpdate',lambda *a:ret())
call('ProcessKey',13,1,0);call('ProcessKey',13,0,0)
assert monitor_events==[1],(monitor_events,get8('gWasFKeyPressed'))
put8(addr('frequencyInputIndex'),0);stub('INPUTBOX_FrequencyIsActive',lambda *a:ret(0))
print('PASS real F+EXIT adds/removes Monitor once; active frequency editor retains EXIT')
# Numeric browsing persists across list membership and does not leak to VFO B.
for ch,group in [(511,1),(512,0),(513,1),(514,1),(599,0)]:attrs[ch]=group<<8
put8(eep+txindex,0);u.mem_write(addr('gInputBox'),bytes([0,5,1,3]));put8(addr('gInputBoxIndex'),4);call('channelMoveSwitch')
assert call('NextMemoryByList',512,1)==513
assert call('NextMemoryByList',513,1)==514
assert call('NextMemoryByList',514,0xffffffff)==513
print('PASS direct unlisted CH513 -> CH514 -> CH515, and back, across list boundaries')
# All four menu settings save through the existing paths and survive reload.
for n in ['vfoScan','vfoRangeSession','scanListOnly','gWasFKeyPressed']:put8(addr(n),0)
resource=store_entry(0)[0];menu_offset=resource+addr('MenuList')-0x91000000
rows=[store[menu_offset+i*8:menu_offset+(i+1)*8] for i in range(menu_count)]
for i in range(4):
 at=next(n for n,row in enumerate(rows) if row[:7].split(b'\0')[0]==('PRICH'+str(i+1)).encode())
 put8(addr('gMenuCursor'),at);put32(addr('gSubMenuSelection'),50+i);call('MENU_AcceptSetting')
 assert struct.unpack('<H',u.mem_read(eep+prio+2*i,2))[0]==50+i
put8(addr('gCurrentFunction'),0)
def save_settings(a,p,n,*unused):
 assert get8('native_depth')==0
 flash[a:a+n]=u.mem_read(p,n);ret()
stub('PY25Q16_WriteBuffer',save_settings)
call('SETTINGS_SaveSettings')
assert flash[0xA131:0xA135]==struct.pack('<2H',50,51)
assert flash[0xA170:0xA174]==struct.pack('<2H',0xA034,0xA035)
flash[0xA160:0xA170]=b'2.3.1.D1'.ljust(16,b'\0')
# the cold reload runs from the options module (4.0) and may migrate settings
stub('PY25Q16_WriteBuffer',lambda a,p,n,*unused:(flash.__setitem__(slice(a,a+n),u.mem_read(p,n)),ret()))
u.mem_write(eep+prio,bytes(8));init_eeprom(count=6000000)
assert bytes(u.mem_read(eep+prio,8))==struct.pack('<4H',50,51,52,53)
print('PASS PRICH1..4 menu values, existing save path, and all four restored after cold settings reload')

flash[0xA170:0xA174]=struct.pack('<2H',52,53)
init_eeprom(count=6000000)
assert bytes(u.mem_read(eep+prio+4,4))==struct.pack('<2H',MR_MAX,MR_MAX)
print('PASS untagged legacy bytes do not enable phantom priorities 3/4')

# POCSAG on one VFO only, three priorities or more: that VFO gets a second visit per cycle, right
# after the other VFO (app/full_watch.inc), so that two of its visits are never more than three
# positions apart; none with POCSAG on both VFOs or on neither, nor with fewer priorities.
POCSAG_LIST = 5
u.mem_write(addr('gListName') + (POCSAG_LIST - 1) * 7, b'POCSAG\0')
put8(eep + rxmode, 2); put8(eep + txindex, 0)
for i, ch in enumerate([10, 11]):
    call('RADIO_InitInfo', eep + vfooff + i * vfosize, ch, 14500000 + ch * 2500); put16(eep + i * 2, ch)
put32(addr('gRxVfo'), eep + vfooff)


def cycle(pocsag, priorities, n=21):
    for ch in [10, 11, 50, 51, 52, 53]:
        attrs[ch] = POCSAG_LIST << 8 if ch in pocsag else 0
    for i in range(4):
        put16(eep + prio + 2 * i, 50 + i if i < priorities else MR_MAX)
    call('APP_FullWatchReset'); call('FullWatchInitialize')
    seen = []
    for _ in range(n):
        call('DualVfoAlternate')
        seen.append(struct.unpack('<H', u.mem_read(get32(addr('gRxVfo')) + save, 2))[0])
    return seen


def period(seen):
    return next(p for p in range(1, len(seen)) if all(seen[i] == seen[i + p] for i in range(len(seen) - p)))


for pocsag, twice in [([11], 11), ([10], 10)]:
    seen = cycle(pocsag, 4)
    p = period(seen); one = seen[:p]
    assert p == 7 and sorted(one) == sorted([10, 11, 11, 50, 51, 52, 53]) or \
        p == 7 and sorted(one) == sorted([10, 10, 11, 50, 51, 52, 53]), seen
    at = [i for i, ch in enumerate(seen) if ch == twice]
    assert max(b - a for a, b in zip(at, at[1:])) <= 4, (pocsag, seen)  # at most three positions between
print('PASS Full Watch, POCSAG on VFO B (then A) with four priorities: two visits per 7-position cycle, '
      'at most three positions apart', flush=True)
seen = cycle([11], 3); at = [i for i, ch in enumerate(seen) if ch == 11]
assert period(seen) == 6 and max(b - a for a, b in zip(at, at[1:])) <= 3, seen
for pocsag, priorities in [([10, 11], 4), ([], 4), ([11], 2), ([50], 4)]:
    seen = cycle(pocsag, priorities)
    assert period(seen) == 2 + priorities and len(set(seen[:2 + priorities])) == 2 + priorities, (pocsag, seen)
print('PASS three priorities: 6 positions, B twice; none on both VFOs, neither, two priorities '
      'or a POCSAG priority: each position once', flush=True)
for ch in [10, 11, 50, 51, 52, 53]:
    attrs[ch] = 0

# VFO switch in Full Watch (GOGUFW 5.1.0): the real long-2 action cycles A -> B -> each loaded
# priority -> A; the priority is shown, received and transmitted in place of B, which keeps its
# watch slot; it survives a VFO reset and goes away when a channel is reconfigured.
for i, ch in enumerate([10, 11]):
    call('RADIO_InitInfo', eep + vfooff + i * vfosize, ch, 14500000 + ch * 2500); put16(eep + i * 2, ch)
for i, ch in enumerate([50, MR_MAX, 52, 50]):
    put16(eep + prio + 2 * i, ch)
put8(eep + rxmode, 2); put8(eep + txindex, 0); put8(addr('gScreenToDisplay'), 0); put32(addr('gCurrentFunction'), 0)
stub('INPUTBOX_FrequencyIsActive', lambda *a: ret(0))
call('APP_FullWatchReset'); call('FullWatchInitialize')
chan = lambda p: struct.unpack('<H', u.mem_read(p + save, 2))[0]
def shown():
    tx = get8_eep = u.mem_read(eep + txindex, 1)[0]
    p = call('APP_GetFullWatchDisplayVfo', tx) or eep + vfooff + tx * vfosize
    return tx, chan(p)
steps = []
for _ in range(5):
    call('ACTION_VfoAB')
    tx, ch = shown()
    assert chan(get32(addr('gRxVfo'))) == ch and get32(addr('gCurrentVfo')) == get32(addr('gRxVfo'))
    steps.append((tx, ch))
assert steps == [(1, 11), (1, 50), (1, 52), (0, 10), (1, 11)], steps
call('ACTION_VfoAB'); assert shown() == (1, 50)
seen = []
for _ in range(4):
    call('DualVfoAlternate'); seen.append(chan(get32(addr('gRxVfo'))))
assert sorted(seen) == [10, 11, 50, 52], seen
call('APP_FullWatchReset'); call('FullWatchInitialize'); assert shown() == (1, 50)
put8(addr('gVfoConfigureMode'), 1); call('ProcessKey', 13, 0, 0)
call('APP_FullWatchReset'); call('FullWatchInitialize'); assert shown() == (1, 11)
put8(eep + rxmode, 1); call('ACTION_VfoAB'); assert shown() == (0, 10)
print('PASS Full Watch VFO switch: A -> B -> P1 -> P3 -> A (missing/duplicate skipped), priority shown '
      'and received in place of B, B still watched; kept across a reset, dropped on a channel change')
