# Joins PNG frames into one animated WebP. Equal frames become one longer frame.
# Use: python Pack.py <frame folder> <output.webp> <frames per second> <quality> [width]
import sys, glob, os
from PIL import Image

Folder, Output, Rate, Quality = sys.argv[1], sys.argv[2], float(sys.argv[3]), int(sys.argv[4])
Width = int(sys.argv[5]) if len(sys.argv) > 5 else 0
Frames, Durations, Last = [], [], None
Files = sorted(glob.glob(Folder + '/*.png'))
for Index, File in enumerate(Files):
    Time = round((Index + 1) * 1000 / Rate) - round(Index * 1000 / Rate)
    Picture = Image.open(File).convert('RGB')
    if Width: Picture = Picture.resize((Width, Picture.height * Width // Picture.width), Image.LANCZOS)
    Data = Picture.tobytes()
    if Data == Last:
        Durations[-1] += Time
        continue
    Frames.append(Picture); Durations.append(Time); Last = Data
Frames[0].save(Output, save_all=True, append_images=Frames[1:], duration=Durations, loop=0, quality=Quality, method=4, minimize_size=False, allow_mixed=True)
print(os.path.basename(Output), Frames[0].size, len(Files), 'frames,', len(Frames), 'kept,', os.path.getsize(Output) // 1024, 'KB')
