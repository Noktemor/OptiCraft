// Returns a palette index plus one; zero leaves the natural voxel unchanged.
uint dimensionRiftObservatory(int u,int v,int y){
 if(y>82)return 0u;
 int a=max(u,-u),b=max(v,-v),d=a+b;
 // Broad stair approaches along one axis meet an octagonal foundation.
 if(a>6){
  int step=77-a;
  if(b<=2&&y<=step)return y==step?22u:6u;
  return 0u;
 }
 if(d>9)return 0u;
 if(y<70)return 6u;
 if(y==70)return d>=8?7u:22u;
 // Stage and supply chest have air above them; the two entrances are opposite.
 if(u==0&&v==3&&y==71)return 21u;
 if(a==6||b==6||d==9){
  if(b<=1&&a==6&&y<=75)return 0u;
  bool pier=(a==6&&b==3)||(b==6&&a==3);
  if(y<=73||(pier&&y<=77))return (pier||y==73)?7u:22u;
 }
 // An open, vertical meridian ring with a luminous keystone.
 if(b<=1&&a<=5&&y>=74){
  int h=y-77,absh=max(h,-h);
  if(y==82&&a==0&&b==0)return 19u;
  if((a==5&&absh<=2)||(absh==4&&a<=2)||(a+absh==7&&a>=3))return b==0?7u:22u;
 }
 if(y>=71&&y<=75&&a==5&&b<=1)return 22u;
 if(y==72&&a==2&&b==5)return 19u;
 return 0u;
}
// Low expedition refuge, with a pitched roof, open doorway and a workbench.
uint dimensionRiftShelter(int u,int v,int y){
 int a=max(u,-u),b=max(v,-v);
 if(u< -6){
  int tread=min(70,78-a);
  if(b<=2&&y<=tread)return y==tread?22u:6u;
  return 0u;
 }
 if(a>7||b>5||y>77)return 0u;
 if(a<=6&&b<=4){
  if(y<70)return 6u;
  if(y==70)return 22u;
  if(y==71&&u==3&&v==2)return 21u;
  if(y==71&&u==4&&v==-2)return 23u;
  if(y<=73&&a==4&&b==3)return y==73?19u:22u;
  if(y<=74&&(a==6||b==4)){
   if(u==-6&&b<=1)return 0u;
   if(y==73&&(a==2||a==3)&&b==4)return 0u;
   return a==6&&b==4?7u:6u;
  }
 }
 int roof=77-b/2;
 return y==roof?(a>=6||b==0?7u:22u):0u;
}
// Cut into the island, with two real stairways, mineral clusters and a cache below grade.
uint dimensionRiftQuarry(int u,int v,int y){
 int a=max(u,-u),b=max(v,-v);
 if(a>10&&b<=1){
  int step=80-a;
  if(y<=step)return y==step?22u:6u;
  return 0u;
 }
 if(a>10||b>6||a+b>13||y>72)return 0u;
 bool stair=b<=1;
 bool rim=a>=9||b==6||a+b>=12;
 int tread=stair?min(70,max(63,61+a)):rim?70:63;
 if(y<tread)return y>=59?6u:0u;
 if(y==tread)return rim&&!stair?4u:22u;
 if(u==0&&v==2&&y==64)return 21u;
 if(y==64&&!stair&&((a==4&&b==4)||(a==6&&b==2)))return 19u;
 if(y==65&&a==4&&b==4)return 19u;
 if(rim&&!stair&&y==71&&(a+b)%2==0)return a==8?19u:4u;
 return y<=70?31u:0u;
}
// Wind stair: an exposed ascending ridge to a high landing and luminous mast.
uint dimensionRiftSpire(int u,int v,int y){
 int b=max(v,-v);
 if(u<8&&b<=1){
  int tread=max(60,75+u);
  if(y==tread)return 22u;
  if(y==tread-1)return 4u;
  if(y<tread&&(u<=-8||u%4==0))return 6u;
  return 0u;
 }
 if(u<8||u>16||b>4||u+b>19)return 0u;
 if(y==83)return 22u;
 if(y==84&&u==11&&v==0)return 21u;
 if(y==84&&(b==4||u+b==19||u==16))return 4u;
 if(y<83&&((u==9&&b==2)||(u==13&&b<=1)))return y<70?6u:4u;
 if(u==14&&b==0&&y>=84&&y<=94)return y==94?19u:7u;
 if(u==14&&b<=2&&(y==89||y==93))return b==2?19u:22u;
 return 0u;
}
// 0 leaves the natural voxel unchanged; 31 explicitly carves air.
// Lower nine bits store the column; the high bits select the site type.
uint dimensionRiftKind(uint code){return code==0u?0u:1u+(code>>9u);}
uint dimensionRiftVoxel(uint code,int y){
 if(code==0u||y<59||y>94)return 0u;
 uint column=(code&511u)-1u;
 int u=int(column%35u)-17,v=int(column/35u)-6;
 uint kind=dimensionRiftKind(code);
 if(kind==1u)return dimensionRiftObservatory(u,v,y);
 if(kind==2u)return dimensionRiftShelter(u,v,y);
 if(kind==3u)return dimensionRiftQuarry(u,v,y);
 if(kind==4u)return dimensionRiftSpire(u,v,y);
 return 0u;
}
