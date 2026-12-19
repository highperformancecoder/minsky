import { CommonModule } from '@angular/common';
import {
  AfterViewInit,
  ChangeDetectionStrategy,
  Component,
  ElementRef,
  HostListener,
  NgZone,
  OnDestroy,
  ViewChild,
} from '@angular/core';
import { ActivatedRoute } from '@angular/router';
import {
  ElectronService,
} from '@minsky/core';
import {
  VariableValue,
  VariableValues,
  events,
  minsky
} from '@minsky/shared';
import { BehaviorSubject, exhaustMap, interval, Observable, startWith, Subject, takeUntil } from 'rxjs';
import { SvgCanvasComponent } from '../svg-canvas/svg-canvas.component';
import { SvgCanvasHelper, SvgVariableTypes } from '../svg-canvas/constants/svg-constants';
import { DataPoint } from '../svg-canvas/interfaces/datapoint';
import { DragStartEvent } from '../svg-canvas/interfaces/dragstart-event';

@Component({
  selector: 'minsky-variable-pane',
  templateUrl: './variable-pane.component.html',
  styleUrls: ['./variable-pane.component.scss'],
  standalone: true,
  imports: [CommonModule, SvgCanvasComponent],
  changeDetection: ChangeDetectionStrategy.OnPush
  
})
export class VariablePaneComponent implements OnDestroy, AfterViewInit {
  @ViewChild('variablePane') variablePaneWrapper: ElementRef;

  @ViewChild(SvgCanvasComponent)
  svgCanvas: SvgCanvasComponent;

  @HostListener('window:resize', ['$event'])
	onResize(event) {
		this.setPositions();
	}

  itemId: number;
  systemWindowId: BigInt;

  allSvgData: DataPoint[];

  svgData$ = new BehaviorSubject<DataPoint[]>(null);

  leftOffset = 0;
  topOffset: number;
  height: number;
  width: number;
  variablePaneContainer: HTMLElement;
  mouseMove$: Observable<MouseEvent>;

  containerWidth$ = new BehaviorSubject<string>(null);
  
  destroy$ = new Subject<{}>();
  private variableSnapshot?: { keys: string[]; revision: number };
  private variableRevision = 0;
  private readonly invalidateVariables = () => { ++this.variableRevision; };

  constructor(
    private electronService: ElectronService,
    private route: ActivatedRoute,
    private zone: NgZone
  ) {
    this.route.queryParams.pipe(takeUntil(this.destroy$)).subscribe((params) => {
      this.itemId = params.itemId;
      this.systemWindowId = params.systemWindowId;
    });
  }

  ngAfterViewInit() {
    this.initEvents();
  }

  windowResize() {
    this.variablePaneContainer = this.variablePaneWrapper
      .nativeElement as HTMLElement;
  }

  initEvents() {
    this.variablePaneContainer = this.variablePaneWrapper
      .nativeElement as HTMLElement;

    // Translate vertical wheel movement (deltaY) to horizontal scrolling
    this.variablePaneContainer.addEventListener('wheel', (evt) => {
      evt.preventDefault();
      this.variablePaneContainer.scrollLeft += evt.deltaY;
    }, { passive: false });

    this.height = Math.round(this.variablePaneContainer.clientHeight);

    // Wiring edits occur in another window. Watch keys for membership changes
    // and invalidate the snapshot when an edit can change a type in place.
    this.electronService.on(events.VARIABLE_PANE_INVALIDATED, this.invalidateVariables);
    this.zone.runOutsideAngular(() => {
      interval(500).pipe(
        startWith(0),
        exhaustMap(() => this.loadVariables()),
        takeUntil(this.destroy$)
      ).subscribe((variables) => {
        if (variables) {
          this.zone.run(() => {
            this.allSvgData = variables;
            this.setPositions();
          });
        }
      });
    });
  }

  private async loadVariables(): Promise<DataPoint[] | undefined> {
    const supportedTypes = ['flow', 'parameter', 'stock', 'integral'];
    const varValues: VariableValues = minsky.variableValues;
    const revision = this.variableRevision;
    const varKeys = await varValues.keys();
    const previous = this.variableSnapshot;
    // The backend can return no result when its command queue is full.
    if (!Array.isArray(varKeys) ||
        (previous?.revision === revision && previous.keys.length === varKeys.length &&
          varKeys.every((key, index) => key === previous.keys[index]))) return;

    const variables: DataPoint[] = [];
    for (const key of varKeys) {
      const varValue: VariableValue = varValues.elem(key);
      const typeName = await varValue.type();
      if (typeof typeName !== 'string') return;
      if (!supportedTypes.includes(typeName)) continue;
      const name = await varValue.name();
      if (typeof name !== 'string') return;
      const trimmedName = name.split(':')[1] ?? name;
      const d = SvgCanvasHelper.createData({ symbol: trimmedName, name: trimmedName, description: await varValue.detailedText(), type: SvgVariableTypes[typeName] });
      d.rotation = 0;
      d.value = await varValue.value();
      d.exponent = this.findExponent(d.value);
      d.value = d.value / Math.pow(10, d.exponent);
      d.minimum = await varValue.sliderMin();
      d.maximum = await varValue.sliderMax();
      variables.push(d);
    }
    if (revision !== this.variableRevision) return;
    this.variableSnapshot = { keys: varKeys, revision };
    return variables;
  }

  setPositions() {
    if (!this.allSvgData || !this.variablePaneContainer || !this.svgCanvas) return;

    const svgData = this.allSvgData.filter(d => {
      return document.forms['variablePane']['variablePane::'+d.type.name].checked;
    });
    svgData.sort((a,b) => {
      if(a.type.name > b.type.name) return 1;
      if(a.type.name < b.type.name) return -1;
      if(a.symbol > b.symbol) return 1;
      if(a.symbol < b.symbol) return -1;
      return 0;
    });

    const columnLength = Math.max(1, Math.round(this.variablePaneContainer.clientHeight / 50));
    const numberOfColumns = svgData.length / columnLength;
    let currentXOffset = 10;
    for(let i = 0; i < numberOfColumns; i++) {
      let maxX = 0;
      for(let j = 0; j < columnLength; j++) {
        const d = svgData[i * columnLength + j];
        if(!d) break;
        maxX = Math.max(maxX, d.dimensions.boundingbox[2]);
      }
      for(let j = 0; j < columnLength; j++) {
        const d = svgData[i * columnLength + j];
        if(!d) break;
        d.x = currentXOffset - d.dimensions.boundingbox[0];
        d.y = 40 + 60 * j;
      }
      currentXOffset += maxX + 20;
    }
    this.containerWidth$.next(`${currentXOffset}px`);
    this.svgData$.next(svgData);
    this.svgCanvas.setDimensions(currentXOffset);
  }

  select(id) {
    this.setPositions();
  }

  findExponent(num: number) {
    if (num === 0) return 0;
    const absNum = Math.abs(num);
    const rawExponent = Math.floor(Math.log10(absNum));
    return Math.floor(rawExponent / 3) * 3;
  }

  async onDragStarted(event: DragStartEvent) {
      await minsky.canvas.addVariable(event.data.name, event.data.type.name);
  }

  ngOnDestroy() {
    this.electronService.removeListener(events.VARIABLE_PANE_INVALIDATED, this.invalidateVariables);
    this.destroy$.next(undefined);
    this.destroy$.complete();
  }
}
